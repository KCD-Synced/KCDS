#include "shape_file.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <utility>

#include "../../files/base64.hpp"
#include "kcd2s/integration/model_shapes.hpp"
#include "kcds/launcher/json.hpp"

namespace kcds::runtime::appearance::shape {
namespace {

namespace json = kcds::launcher::json;

// A skin has no more.
constexpr std::size_t kMostVertices = 65535;
constexpr std::size_t kMostValues = 4096;
constexpr std::size_t kMostNames = 4096;
constexpr std::size_t kMostGridPoints = 1024 * 1024;
constexpr std::size_t kMostLimbs = 64;
constexpr std::size_t kMostJoints = 4096;
// No length or share of a body is larger.
constexpr double kMostNumber = 100.0;
constexpr std::size_t kMostBones = 64;
constexpr std::size_t kLongestJoint = 64;
// Metres.
constexpr float kShortestLimb = 0.001f;
constexpr float kShortestWay = 0.001f;
constexpr float kGridUnit = 0.0001f;

bool read_number(const json::Value& value, float& number) {
  const double read = value.is_number() ? value.number() : kMostNumber * 2.0;
  number = float(read);
  // Also false for what is no number.
  return std::abs(read) <= kMostNumber;
}

template <std::size_t Count>
bool read_numbers(const json::Value& value, std::array<float, Count>& numbers) {
  if (!value.is_array() || value.size() != Count) {
    return false;
  }
  for (std::size_t index = 0; index < Count; ++index) {
    if (!read_number(value.at(index), numbers[index])) {
      return false;
    }
  }
  return true;
}

bool read_values(const json::Value& value, std::vector<float>& values) {
  if (!value.is_array() || value.size() == 0 || value.size() > kMostValues) {
    return false;
  }
  values.resize(value.size());
  for (std::size_t index = 0; index < values.size(); ++index) {
    if (!read_number(value.at(index), values[index])) {
      return false;
    }
  }
  return true;
}

bool read_step(const json::Value& value, float& step) {
  return read_number(value, step) && step > 0.0f;
}

bool read_line(const json::Value& value, std::optional<Line>& line) {
  line.emplace();
  return read_number(value.member("from"), line->from) &&
         read_step(value.member("step"), line->step) &&
         read_values(value.member("values"), line->values);
}

// x y z of points in tenths of a millimetre.
bool read_points(const json::Value& value, std::vector<std::int16_t>& points) {
  std::vector<std::uint8_t> bytes;
  if (!files::decode_base64(value.string(), bytes) || bytes.size() % 6 != 0) {
    return false;
  }
  points.resize(bytes.size() / 2);
  for (std::size_t index = 0; index < points.size(); ++index) {
    points[index] = std::int16_t(std::uint16_t(bytes[index * 2] | bytes[index * 2 + 1] << 8));
  }
  return true;
}

bool read_grid(const json::Value& value, std::optional<Grid>& grid) {
  grid.emplace();
  const json::Value& size = value.member("size");
  if (!read_numbers(value.member("from"), grid->from) ||
      !read_step(value.member("step"), grid->step) || !size.is_array() || size.size() != 3) {
    return false;
  }
  std::size_t points = 1;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    std::int64_t count = 0;
    if (!size.at(axis).as_integer(count) || count < 1 || count > std::int64_t(kMostGridPoints)) {
      return false;
    }
    grid->size[axis] = std::size_t(count);
    points *= grid->size[axis];
    if (points > kMostGridPoints) {
      return false;
    }
  }
  return read_points(value.member("data"), grid->data) && grid->data.size() == points * 3;
}

bool read_fitted(const json::Value& value, ShapeFile& file) {
  for (const auto& [model, places] : value.members()) {
    std::vector<std::int16_t> points;
    if (!kcd2s::integration::is_shape_model(model) || !read_points(places, points) ||
        points.empty() || points.size() > kMostVertices * 3) {
      return false;
    }
    std::vector<float>& positions = file.fitted[model];
    for (const std::int16_t point : points) {
      positions.push_back(float(point) * kGridUnit);
    }
  }
  return !file.fitted.empty();
}

bool read_ends(const json::Value& value, Vector3& from, Vector3& to) {
  return read_numbers(value.member("from"), from) && read_numbers(value.member("to"), to) &&
         std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]) >= kShortestLimb;
}

bool is_joint_name(const std::string& name) {
  return !name.empty() && name.size() <= kLongestJoint &&
         std::all_of(name.begin(), name.end(), [](char letter) { return letter >= ' '; });
}

bool read_bones(const json::Value& value, std::vector<FileBone>& bones) {
  if (value.members().size() > kMostBones) {
    return false;
  }
  for (const auto& [joint, ends] : value.members()) {
    FileBone bone;
    bone.joint = joint;
    bone.parent = ends.member("parent").string();
    if (!is_joint_name(joint) || !is_joint_name(bone.parent) ||
        !read_ends(ends, bone.from, bone.to)) {
      return false;
    }
    bones.push_back(std::move(bone));
  }
  return true;
}

bool read_lengths(const json::Value& value, const std::vector<FileBone>& bones,
                  std::vector<float>& lengths) {
  lengths.assign(bones.size(), 0.0f);
  for (const auto& [joint, share] : value.members()) {
    const auto found = std::find_if(bones.begin(), bones.end(), [&joint = joint](const auto& bone) {
      return bone.joint == joint;
    });
    if (found == bones.end()) {
      return false;
    }
    float& length = lengths[std::size_t(found - bones.begin())];
    if (!read_number(share, length) || std::fabs(length) > kcd2s::integration::kMostLength) {
      return false;
    }
  }
  return true;
}

bool read_swing(const json::Value& value, const char* name, float most,
                std::optional<float>& number) {
  if (!value.has(name)) {
    return true;
  }
  return read_number(value.member(name), number.emplace()) && *number >= 0.0f && *number <= most;
}

bool read_swings(const json::Value& value, FilePart& part) {
  if (value.members().size() > kMostSwings) {
    return false;
  }
  for (const auto& [joint, how] : value.members()) {
    animation::Swing swing;
    if (!is_joint_name(joint) || !how.is_object() ||
        !read_swing(how, "angle", kMostSwingAngle, swing.angle) ||
        !read_swing(how, "stiffness", kMostSwingForce, swing.stiffness) ||
        !read_swing(how, "damping", kMostSwingDamping, swing.damping) ||
        !read_swing(how, "gravity", kMostSwingForce, swing.gravity)) {
      return false;
    }
    part.swings.emplace_back(joint, swing);
  }
  return true;
}

using LimbNumbers = std::map<std::string, int>;

bool read_part(const json::Value& value, const LimbNumbers& numbers,
               const std::vector<FileBone>& bones, FilePart& part) {
  if (!value.is_object() ||
      (value.has("growth") && !read_line(value.member("growth"), part.growth)) ||
      (value.has("moves") && !read_grid(value.member("moves"), part.moves)) ||
      (value.has("hanging") && !read_grid(value.member("hanging"), part.hanging)) ||
      !read_lengths(value.member("lengths"), bones, part.lengths) ||
      !read_swings(value.member("swings"), part)) {
    return false;
  }
  for (const char* what : {"growth", "moves", "hanging", "limbs", "limbMoves", "lengths"}) {
    part.reshapes = part.reshapes || value.has(what);
  }
  part.limbs.resize(numbers.size());
  for (const auto& [limb, values] : value.member("limbs").members()) {
    const auto found = numbers.find(limb);
    if (found == numbers.end() || !read_values(values, part.limbs[std::size_t(found->second)])) {
      return false;
    }
  }
  part.limb_moves.resize(numbers.size());
  for (const auto& [limb, grid] : value.member("limbMoves").members()) {
    const auto found = numbers.find(limb);
    if (found == numbers.end() || !read_grid(grid, part.limb_moves[std::size_t(found->second)])) {
      return false;
    }
  }
  return true;
}

// The value at `place`, counted in steps from the first.
float value_at(const std::vector<float>& values, float place) {
  const float last = float(values.size() - 1);
  const float held = std::clamp(place, 0.0f, last);
  const auto low = std::size_t(held);
  const std::size_t high = std::min(low + 1, values.size() - 1);
  return values[low] + (values[high] - values[low]) * (held - float(low));
}

Vector3 move_in(const Grid& grid, const Vector3& place) {
  std::array<std::size_t, 3> low{};
  std::array<std::size_t, 3> high{};
  std::array<float, 3> share{};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const float steps =
        std::clamp((place[axis] - grid.from[axis]) / grid.step, 0.0f, float(grid.size[axis] - 1));
    low[axis] = std::size_t(steps);
    high[axis] = std::min(low[axis] + 1, grid.size[axis] - 1);
    share[axis] = steps - float(low[axis]);
  }
  Vector3 move{};
  for (unsigned corner = 0; corner < 8; ++corner) {
    std::array<std::size_t, 3> at{};
    float weight = 1.0f;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const bool upper = (corner >> axis & 1u) != 0;
      at[axis] = upper ? high[axis] : low[axis];
      weight *= upper ? share[axis] : 1.0f - share[axis];
    }
    const std::size_t point = (at[2] * grid.size[1] + at[1]) * grid.size[0] + at[0];
    for (std::size_t axis = 0; axis < 3; ++axis) {
      move[axis] += weight * float(grid.data[point * 3 + axis]) * kGridUnit;
    }
  }
  return move;
}

// Adds a way's direction; a place on the middle line has none.
void add_direction(const Vector3& way, float share, Vector3& to) {
  const float length = length_of(way);
  if (length > kShortestWay) {
    to = moved(to, way, share / length);
  }
}

// Adds `share` of the grid's move at `place`.
void add_move(const std::optional<Grid>& grid, const Vector3& place, float share, Vector3& move) {
  if (!grid) {
    return;
  }
  move = moved(move, move_in(*grid, place), share);
}

void add_trunk_move(const FilePart& part, const Vector3& place, const Vector3& off_middle,
                    bool hangs, float weight, Vector3& move) {
  if (part.growth) {
    const Line& line = *part.growth;
    move =
        moved(move, off_middle, weight * value_at(line.values, (place[2] - line.from) / line.step));
  }
  add_move(hangs && part.hanging ? part.hanging : part.moves, place, weight, move);
}

// Where each joint of a skin belongs: a limb's number or kTrunk.
std::vector<int> places_of(const ShapeFile& file, const std::vector<refit::Joint>& joints) {
  std::vector<int> places(joints.size(), ShapeFile::kTrunk);
  for (std::size_t index = 0; index < joints.size(); ++index) {
    int at = int(index);
    // A joint's parent stands before it, so this ends.
    while (at >= 0) {
      const auto found = file.joints.find(joints[std::size_t(at)].name);
      if (found != file.joints.end()) {
        places[index] = found->second;
        break;
      }
      const int parent = joints[std::size_t(at)].parent;
      at = parent < at ? parent : -1;
    }
  }
  return places;
}

// A place's way from a limb's middle line, and how far along the limb it lies, 0 to 1.
Vector3 off_limb(const FileLimb& limb, const Vector3& place, float& along) {
  Vector3 line{};
  float length = 0.0f;
  float reach = 0.0f;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    line[axis] = limb.to[axis] - limb.from[axis];
    length += line[axis] * line[axis];
    reach += line[axis] * (place[axis] - limb.from[axis]);
  }
  along = reach / length;
  Vector3 off{};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    off[axis] = place[axis] - limb.from[axis] - line[axis] * along;
  }
  return off;
}

// How far along a bone a place lies, 0 to 1.
float along_bone(const FileBone& bone, const Vector3& place) {
  const Vector3 way = minus(bone.to, bone.from);
  return std::clamp(dot(way, minus(place, bone.from)) / dot(way, way), 0.0f, 1.0f);
}

// A bone that stretches what follows a joint, and how far along it the joint itself goes, as the
// pose has it (animation/bone_stretch.hpp).
struct Stretched {
  std::size_t bone = 0;
  float joint_along = 0.0f;
};

// For each joint of a skin the bones that begin at it or that it lies beside.
std::vector<std::vector<Stretched>> stretched_by(const std::vector<FileBone>& bones,
                                                 const std::vector<refit::Joint>& joints) {
  std::vector<std::vector<Stretched>> result(joints.size());
  for (std::size_t index = 0; index < joints.size(); ++index) {
    const refit::Joint& joint = joints[index];
    const bool ends_one = std::any_of(
        bones.begin(), bones.end(), [&](const FileBone& bone) { return bone.joint == joint.name; });
    for (std::size_t bone = 0; bone < bones.size(); ++bone) {
      if (bones[bone].parent == joint.name) {
        result[index].push_back({bone, 0.0f});
      } else if (!ends_one && joint.parent >= 0 &&
                 joints[std::size_t(joint.parent)].name == bones[bone].parent) {
        const Vector3 place = {joint.bind[3], joint.bind[7], joint.bind[11]};
        const float along = along_bone(bones[bone], place);
        if (along > 0.0f) {
          result[index].push_back({bone, along});
        }
      }
    }
  }
  return result;
}

}  // namespace

bool parse_shape_file(const std::vector<std::uint8_t>& bytes, ShapeFile& file, std::string& error) {
  file = ShapeFile{};
  json::Value all;
  json::Limits limits;
  limits.max_bytes = kMostFileBytes;
  if (!json::parse(std::string(bytes.begin(), bytes.end()), limits, all, error)) {
    return false;
  }
  std::int64_t version = 0;
  if (!all.member("version").as_integer(version) || version != 1) {
    error = "its version is not 1";
    return false;
  }
  if (all.has("fitted")) {
    if (!read_fitted(all.member("fitted"), file)) {
      error = "fitted is not { <model>.skin: places }";
      return false;
    }
    if (!all.has("parts")) {
      return true;
    }
  }
  if (all.has("spare") && (!read_number(all.member("spare").member("share"), file.spare_share) ||
                           !read_number(all.member("spare").member("most"), file.spare_most) ||
                           file.spare_share < 0.0f || file.spare_most < 0.0f)) {
    error = "spare is not { share, most }";
    return false;
  }
  const std::size_t part_count = all.member("parts").members().size();
  if (all.member("limbs").members().size() > kMostLimbs ||
      all.member("joints").members().size() > kMostJoints || part_count == 0 ||
      part_count > kcd2s::integration::kMaxShapeParts) {
    error = "it has no parts or too many limbs, joints or parts";
    return false;
  }
  LimbNumbers numbers;
  for (const auto& [name, value] : all.member("limbs").members()) {
    FileLimb limb;
    if (!read_ends(value, limb.from, limb.to)) {
      error = "the limb " + name + " has no two ends";
      return false;
    }
    limb.leg = value.member("leg").boolean();
    numbers.emplace(name, int(file.limbs.size()));
    file.limbs.push_back(limb);
  }
  for (const auto& [joint, value] : all.member("joints").members()) {
    const auto found = numbers.find(value.string());
    if (found == numbers.end() && value.string() != "trunk") {
      error = "the joint " + joint + " is on no limb of the file";
      return false;
    }
    file.joints.emplace(joint, found == numbers.end() ? ShapeFile::kTrunk : found->second);
  }
  if (!read_bones(all.member("bones"), file.bones)) {
    error = "bones is not { <joint>: { parent, from, to } }";
    return false;
  }
  const json::Value& trousers = all.member("trousers");
  if (trousers.size() > kMostNames) {
    error = "it names too many trousers";
    return false;
  }
  for (std::size_t index = 0; index < trousers.size(); ++index) {
    file.trousers.insert(trousers.at(index).string());
  }
  for (const auto& [name, value] : all.member("parts").members()) {
    FilePart part;
    part.name = name;
    if (!kcd2s::integration::is_shape_name(name) || !read_part(value, numbers, file.bones, part)) {
      error = "the part " + name + " is not one";
      return false;
    }
    file.parts.push_back(std::move(part));
  }
  if (std::none_of(file.parts.begin(), file.parts.end(),
                   [](const FilePart& part) { return part.reshapes; })) {
    return true;
  }
  if (!read_numbers(all.member("middle"), file.middle) || file.middle[2] <= file.middle[0]) {
    error = "middle is not [hips height, depth, neck height, depth]";
    return false;
  }
  if (file.joints.empty()) {
    error = "it has no joints";
    return false;
  }
  return true;
}

Vector3 off_trunk(const std::array<float, 4>& middle, const Vector3& place) {
  const float up = std::clamp((place[2] - middle[0]) / (middle[2] - middle[0]), 0.0f, 1.0f);
  return {place[0], place[1] - (middle[1] + (middle[3] - middle[1]) * up), 0.0f};
}

std::vector<std::vector<Vector3>> moves_of(const ShapeFile& file, const refit::SkinFile& skin,
                                           Wear wear, bool whole_body) {
  const std::size_t count = skin.positions.size() / 3;
  if (count == 0 || skin.influences.size() != count ||
      std::none_of(file.parts.begin(), file.parts.end(),
                   [](const FilePart& part) { return part.reshapes; })) {
    return {};
  }
  const bool hangs = wear == Wear::Hanging;
  const float spare_share = wear == Wear::Body ? 0.0f : file.spare_share;
  const std::vector<int> places = places_of(file, skin.joints);
  const std::vector<std::vector<Stretched>> stretched =
      stretched_by(whole_body ? file.bones : std::vector<FileBone>(), skin.joints);
  std::vector<std::vector<Vector3>> moves(file.parts.size(), std::vector<Vector3>(count));
  // What the longer bones add to one vertex.
  std::vector<Vector3> stretches(file.parts.size());
  for (std::size_t vertex = 0; vertex < count; ++vertex) {
    const Vector3 place = place_at(skin.positions, vertex);
    const refit::Influence& influence = skin.influences[vertex];
    float on_trunk = 0.0f;
    std::fill(stretches.begin(), stretches.end(), Vector3{});
    // Away from the middle lines of all it belongs to.
    Vector3 outward{};
    for (std::size_t k = 0; k < influence.joints.size(); ++k) {
      const float weight = influence.weights[k];
      if (weight <= 0.0f || influence.joints[k] >= places.size()) {
        continue;
      }
      for (const Stretched& one : stretched[influence.joints[k]]) {
        const FileBone& bone = file.bones[one.bone];
        const float by = weight * (along_bone(bone, place) - one.joint_along);
        for (std::size_t part = 0; part < file.parts.size(); ++part) {
          stretches[part] = moved(stretches[part], minus(bone.to, bone.from),
                                  by * file.parts[part].lengths[one.bone]);
        }
      }
      const int number = places[influence.joints[k]];
      const FileLimb* limb = number >= 0 ? &file.limbs[std::size_t(number)] : nullptr;
      if (!limb || (hangs && limb->leg)) {
        on_trunk += weight;
        continue;
      }
      float along = 0.0f;
      const Vector3 off = off_limb(*limb, place, along);
      add_direction(off, weight, outward);
      for (std::size_t part = 0; part < file.parts.size(); ++part) {
        add_move(file.parts[part].limb_moves[std::size_t(number)], place, weight,
                 moves[part][vertex]);
        const std::vector<float>& values = file.parts[part].limbs[std::size_t(number)];
        if (values.empty()) {
          continue;
        }
        moves[part][vertex] = moved(moves[part][vertex], off,
                                    weight * value_at(values, along * float(values.size() - 1)));
      }
    }
    const Vector3 off_middle = off_trunk(file.middle, place);
    add_direction(off_middle, on_trunk, outward);
    for (std::size_t part = 0; part < file.parts.size() && on_trunk > 0.0f; ++part) {
      add_trunk_move(file.parts[part], place, off_middle, hangs, on_trunk, moves[part][vertex]);
    }
    for (std::size_t part = 0; part < file.parts.size() && spare_share > 0.0f; ++part) {
      Vector3& move = moves[part][vertex];
      move = moved(move, outward, std::min(file.spare_most, spare_share * length_of(move)));
    }
    for (std::size_t part = 0; part < file.parts.size(); ++part) {
      moves[part][vertex] = moved(moves[part][vertex], stretches[part], 1.0f);
    }
  }
  return moves;
}

namespace {

// The cloth of a skirt lies this far outside a weapon that hangs beside the leg, metres: as much as
// its folds and the room in it for a step come to.
constexpr float kSkirtOverLeg = 0.10f;
// A weapon goes at most this much farther out than the trunk beside it, metres.
constexpr float kMostWithLeg = 0.10f;

// How far along `out` a skirt goes over the leg that lies under a place, 0 for none.
float leg_under(const ShapeFile& file, const FilePart& part, const Vector3& place,
                const Vector3& out) {
  float nearest = INFINITY;
  float along_leg = 0.0f;
  std::size_t leg = 0;
  Vector3 off{};
  for (std::size_t number = 0; number < file.limbs.size(); ++number) {
    float along = 0.0f;
    const Vector3 way = off_limb(file.limbs[number], place, along);
    const float distance = length_of(way);
    if (file.limbs[number].leg && along >= 0.0f && along <= 1.0f && distance < nearest) {
      nearest = distance;
      along_leg = along;
      leg = number;
      off = way;
    }
  }
  if (nearest <= kShortestWay || nearest == INFINITY) {
    return 0.0f;
  }
  const Vector3 middle = minus(place, off);
  off = moved({}, off, (nearest + kSkirtOverLeg) / nearest);
  Vector3 move{};
  if (leg < part.limb_moves.size()) {
    add_move(part.limb_moves[leg], moved(middle, off, 1.0f), 1.0f, move);
  }
  if (leg < part.limbs.size() && !part.limbs[leg].empty()) {
    const std::vector<float>& values = part.limbs[leg];
    move = moved(move, off, value_at(values, along_leg * float(values.size() - 1)));
  }
  return dot(move, out);
}

}  // namespace

Vector3 weapon_move(const ShapeFile& file, const FilePart& part, const Vector3& place) {
  const Vector3 off = off_trunk(file.middle, place);
  Vector3 out{};
  add_direction(off, 1.0f, out);
  // Cloth can hang past the belly or follow the body closely. Leave room for both.
  const auto reach = [&](bool hangs) {
    Vector3 move{};
    add_trunk_move(part, place, off, hangs, 1.0f, move);
    return dot(move, out) + std::min(file.spare_most, file.spare_share * length_of(move));
  };
  float distance = reach(false);
  if (part.hanging) {
    distance = std::max(distance, reach(true));
  }
  // A skirt is kept over legs that grow more than it does (keep_over_body).
  if (distance > 0.0f) {
    distance = std::clamp(leg_under(file, part, place, out), distance, distance + kMostWithLeg);
  }
  // Loose cloth follows a slimmer body less than what lies close to it, so a weapon that came in
  // all the way would sink into the folds under it.
  constexpr float kInwards = 0.75f;
  return moved({}, out, distance < 0.0f ? kInwards * distance : distance);
}

std::vector<float> apart_from_folds(const ShapeFile& file, const refit::SkinFile& skin) {
  // A vertex belongs to one of them from this share of its weight on.
  constexpr float kMixed = 0.6f;
  const std::vector<int> places = places_of(file, skin.joints);
  std::vector<float> apart;
  apart.reserve(skin.influences.size());
  for (const refit::Influence& influence : skin.influences) {
    float on_limbs = 0.0f;
    float all = 0.0f;
    for (std::size_t k = 0; k < influence.joints.size(); ++k) {
      const bool known = influence.joints[k] < places.size();
      const float weight = known ? influence.weights[k] : 0.0f;
      all += weight;
      on_limbs += known && places[influence.joints[k]] >= 0 ? weight : 0.0f;
    }
    const float share = all > 0.0f ? on_limbs / all : 0.0f;
    apart.push_back(
        std::clamp((std::max(share, 1.0f - share) - kMixed) / (1.0f - kMixed), 0.0f, 1.0f));
  }
  return apart;
}

}  // namespace kcds::runtime::appearance::shape
