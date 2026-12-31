#include "hung_things.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>

#include "../groups.hpp"

namespace kcds::runtime::appearance::shape {
namespace {

// The longest side of a thing, metres.
constexpr float kLargest = 0.4f;
// The joints of simulated cloth, which the simulation moves.
constexpr const char* kClothJoint = "vcloth_joint";
// The joint the neck and the arms begin at. What hangs from there up, such as a braid or the tail
// of a hood, bends with what it lies on.
constexpr const char* kTopOfTrunk = "Spine4";
// A vertex that follows a thing's joints by more than this belongs to the thing itself.
constexpr float kOnThing = 0.5f;
constexpr int kNone = -1;

// For each joint the first above it that is the piece's own as well, or itself, when it hangs from
// the trunk; kNone for the others. The file does not name every joint of the limbs: the toes of a
// boot are not a thing hung on it.
std::vector<int> own_joints(const ShapeFile& file, const std::vector<refit::Joint>& joints) {
  std::vector<int> own(joints.size(), kNone);
  std::vector<bool> on_trunk(joints.size(), false);
  for (std::size_t index = 0; index < joints.size(); ++index) {
    const refit::Joint& joint = joints[index];
    // A joint's parent stands before it.
    const bool below = joint.parent >= 0 && joint.parent < int(index);
    const auto known = file.joints.find(joint.name);
    const bool lengthened =
        std::any_of(file.bones.begin(), file.bones.end(),
                    [&](const FileBone& bone) { return bone.joint == joint.name; });
    if (known != file.joints.end() || lengthened) {
      on_trunk[index] = known != file.joints.end() && known->second == ShapeFile::kTrunk &&
                        joint.name != kTopOfTrunk &&
                        (!below || on_trunk[std::size_t(joint.parent)]);
      continue;
    }
    on_trunk[index] = below && on_trunk[std::size_t(joint.parent)];
    if (!on_trunk[index] || joint.name.rfind(kClothJoint, 0) == 0) {
      continue;
    }
    const int above = own[std::size_t(joint.parent)];
    own[index] = above == kNone ? int(index) : above;
  }
  return own;
}

// The connected pieces of a mesh.
Groups pieces_of(const std::vector<float>& positions, const std::vector<std::uint32_t>& indices) {
  Groups pieces(positions.size() / 3);
  // At a seam of the texture several vertices lie in one place.
  std::map<Vector3, std::uint32_t> known;
  for (std::uint32_t vertex = 0; vertex < positions.size() / 3; ++vertex) {
    pieces.join(known.try_emplace(place_at(positions, vertex), vertex).first->second, vertex);
  }
  for (std::size_t first = 0; first + 2 < indices.size(); first += 3) {
    pieces.join(indices[first], indices[first + 1]);
    pieces.join(indices[first], indices[first + 2]);
  }
  return pieces;
}

struct Box {
  Vector3 low{INFINITY, INFINITY, INFINITY};
  Vector3 high{-INFINITY, -INFINITY, -INFINITY};

  void take(const float* place) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      low[axis] = std::min(low[axis], place[axis]);
      high[axis] = std::max(high[axis], place[axis]);
    }
  }

  float longest() const {
    return std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
  }
};

}  // namespace

std::shared_ptr<const HungThings> things_hung(const ShapeFile& file, const refit::SkinFile& skin,
                                              const cut::SkinSurface& surface) {
  const std::vector<int> own = own_joints(file, skin.joints);
  const std::size_t count = skin.influences.size();
  if (std::all_of(own.begin(), own.end(), [](int joint) { return joint == kNone; }) ||
      skin.positions.size() != count * 3) {
    return nullptr;
  }
  Groups pieces = pieces_of(skin.positions, surface.indices);
  std::map<std::uint32_t, Box> boxes;
  for (std::uint32_t vertex = 0; vertex < count; ++vertex) {
    boxes[pieces.find(vertex)].take(&skin.positions[vertex * 3]);
  }
  std::map<int, HungThings::Thing> things;
  for (std::uint32_t vertex = 0; vertex < count; ++vertex) {
    if (boxes[pieces.find(vertex)].longest() > kLargest) {
      continue;
    }
    const refit::Influence& influence = skin.influences[vertex];
    int joint = kNone;
    float share = 0.0f;
    float all = 0.0f;
    for (std::size_t k = 0; k < influence.joints.size(); ++k) {
      const float weight = influence.weights[k];
      all += weight;
      if (weight > 0.0f && influence.joints[k] < own.size() && own[influence.joints[k]] != kNone) {
        joint = own[influence.joints[k]];
        share += weight;
      }
    }
    if (joint != kNone) {
      things[joint].emplace_back(vertex, share / all);
    }
  }
  std::erase_if(things, [](const auto& thing) {
    return std::none_of(thing.second.begin(), thing.second.end(),
                        [](const auto& vertex) { return vertex.second > kOnThing; });
  });
  if (things.empty()) {
    return nullptr;
  }
  auto found = std::make_shared<HungThings>();
  for (auto& [joint, thing] : things) {
    found->things.push_back(std::move(thing));
  }
  found->positions = skin.positions;
  return found;
}

namespace {

// How far a thing goes along `way`, which has length 1.
float reach_of(const HungThings& hung, const HungThings::Thing& thing,
               const std::vector<Vector3>& moves, const Vector3& way) {
  // Of the vertices behind each other in columns this wide the last is on the back, metres.
  constexpr float kColumn = 0.02f;
  // From the mean move of the back to its farthest.
  constexpr float kTowardsFarthest = 0.75f;
  // Two ways across.
  const bool upright = std::fabs(way[2]) > 0.7f;
  const Vector3 aside = upright ? Vector3{0.0f, way[2], -way[1]} : Vector3{way[1], -way[0], 0.0f};
  const Vector3 along = cross(way, aside);
  // For each column how far out its last vertex lies, and how far that goes.
  std::map<std::pair<int, int>, std::pair<float, float>> back;
  for (const auto& [vertex, share] : thing) {
    if (share <= kOnThing) {
      continue;
    }
    const Vector3 place = place_at(hung.positions, vertex);
    const std::pair column{int(std::floor(dot(place, aside) / kColumn)),
                           int(std::floor(dot(place, along) / kColumn))};
    const std::pair last{dot(place, way), dot(moves[vertex], way)};
    const auto [found, added] = back.try_emplace(column, last);
    if (!added && last < found->second) {
      found->second = last;
    }
  }
  float sum = 0.0f;
  float farthest = back.begin()->second.second;
  for (const auto& [column, last] : back) {
    sum += last.second;
    farthest = std::max(farthest, last.second);
  }
  const float mean = sum / float(back.size());
  return mean + (farthest - mean) * kTowardsFarthest;
}

}  // namespace

void keep_whole(const HungThings& hung, std::vector<Vector3>& moves) {
  for (const HungThings::Thing& thing : hung.things) {
    Vector3 way{};
    for (const auto& [vertex, share] : thing) {
      way = moved(way, moves[vertex], share);
    }
    const float length = length_of(way);
    for (float& part : way) {
      part = length > 0.0f ? part / length : 0.0f;
    }
    const float reach = reach_of(hung, thing, moves, way);
    for (const auto& [vertex, share] : thing) {
      moves[vertex] = moved(moved({}, moves[vertex], 1.0f - share), way, reach * share);
    }
  }
}

}  // namespace kcds::runtime::appearance::shape
