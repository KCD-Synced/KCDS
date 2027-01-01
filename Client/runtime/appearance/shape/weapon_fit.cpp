#include "weapon_fit.hpp"

#include <algorithm>
#include <cmath>
#include <set>

#include "step_room.hpp"

namespace kcds::runtime::appearance::shape {
namespace {

namespace ik = animation::hand_ik;

// The joints worn weapons hang on, and the body joint each keeps its place to where that is not its
// parent. A woman's slots hang elsewhere in her skeleton but are placed as on a man
// (female_retarget.cpp), so next to her own parent they move whenever she bends. Nothing held in a
// hand is among them. An axe and a quiver hang down along the skirt.
struct Slot {
  const char* name;
  const char* placed_on = nullptr;
  bool hangs_down = false;
};
constexpr Slot kSlots[] = {{"LeftWeaponSecondaryBelt", "Spine1"},
                           {"LeftWeaponSheath", "Spine1"},
                           {"LeftWeaponEnd", "Spine1"},
                           {"LeftWeaponSlot", "Spine1"},
                           {"RightWeaponRoot", nullptr, true},
                           {"RightWeaponSlot"},
                           {"DaggerSlot"},
                           {"BackSlot_bow"},
                           {"BackSlot_crossbow"},
                           {"BackSlot_quiver", "Hips", true},
                           {"BackSlot_shield"}};

bool is_slot(const std::string& joint) {
  return std::any_of(std::begin(kSlots), std::end(kSlots),
                     [&](const Slot& slot) { return joint == slot.name; });
}

// A hand this near to where a weapon was goes all the way with it, one this far away not at all
// (metres). In the clips the left hand rests up to 14 cm from the scabbard, and the right hand
// hangs more than 35 cm away from it.
constexpr float kHandOnWeapon = 0.15f;
constexpr float kHandAway = 0.30f;

// A skirt grows more the farther down it is, so what hangs along it leans out with it: by what the
// clothes do this far below its upper end (metres), and at most so much (radians).
constexpr float kLiesDown = 0.15f;
constexpr float kMostLean = 0.14f;
// What hangs straight down lies on the skirt as far as this, a scabbard only right below its mouth.
constexpr float kAlongSkirt = 0.35f;

Vector3 on_axes(const float q[4], const Vector3& move) {
  const float inverse[] = {-q[0], -q[1], -q[2], q[3]};
  Vector3 local{};
  animation::arm_ik::rotate(inverse, move.data(), local.data());
  return local;
}

Vector3 position(const ik::QuatT& joint) {
  return {joint.t[0], joint.t[1], joint.t[2]};
}

// How far what lies on the clothes at a place goes with a part: as far as a skirt there, which
// makes room for the steps of a body that stands with its hips at this height.
Vector3 clothes_move(const WeaponPart& part, const Vector3& place, float hips) {
  constexpr float kApart = 0.02f;
  const auto move_at = [&](float below) {
    return weapon_move(*part.file, part.file->parts[part.part],
                       {place[0], place[1], place[2] - below});
  };
  const Vector3 move = move_at(0.0f);
  const float own = length_of(move);
  const float below_hips = hips - place[2];
  if (below_hips <= 0.0f || dot(move, off_trunk(part.file->middle, place)) <= 0.0f) {
    return move;
  }
  float farthest = own;
  for (float below = kApart; below < kStepEnds; below += kApart) {
    farthest = std::max(farthest, length_of(move_at(below)) * counts_in_step(below));
  }
  return moved(move, move, further_for_step(own, farthest, below_hips) / own);
}

// How a weapon with its upper end at `mouth` and its far end at `tip` goes with a part. The mouth
// of a scabbard is where it lies against the body: the hilt stands in the air, where the same
// growth is farther. It never leans in, also when a part makes the body slimmer.
WeaponWay hanging_way(const WeaponPart& part, const Vector3& mouth, const Vector3& tip, float along,
                      float hips) {
  WeaponWay way{clothes_move(part, mouth, hips), {}};
  const Vector3 down = minus(tip, mouth);
  const float length = length_of(down);
  const float distance = length_of(way.by);
  if (length <= 0.0f || distance <= 0.0f) {
    return way;
  }
  const bool inwards = dot(way.by, off_trunk(part.file->middle, mouth)) < 0.0f;
  const Vector3 out = moved({}, way.by, (inwards ? -1.0f : 1.0f) / distance);
  float lean = 0.0f;
  constexpr float kApart = 0.05f;
  for (float far_down = kLiesDown; far_down < along + kApart / 2; far_down += kApart) {
    const Vector3 below = clothes_move(part, moved(mouth, down, far_down / length), hips);
    lean = std::max(lean, dot(minus(below, way.by), out) / far_down);
  }
  lean = std::min(lean, kMostLean);
  way.turn = moved({}, cross(down, out), lean / length);
  return way;
}

}  // namespace

WeaponParts weapon_parts(const std::vector<Layer>& layers) {
  WeaponParts parts;
  std::set<std::string> seen;
  for (const Layer& layer : layers) {
    // The weights of repeated files have already been added. Leaving layers still have a weight.
    if (!layer.models.empty() || !seen.insert(layer.path).second) {
      continue;
    }
    for (std::size_t index = 0; index < layer.file->parts.size(); ++index) {
      const FilePart& part = layer.file->parts[index];
      if (part.growth || part.moves || part.hanging) {
        parts.push_back({shape_name(layer, part.name), layer.file, index});
      }
    }
  }
  return parts;
}

std::vector<WeaponMount> weapon_mounts(const ik::Pose& pose, const WeaponParts& parts,
                                       const std::function<int(const char*)>& joint_id,
                                       const std::function<const ik::QuatT*(int)>& rest) {
  std::vector<int> roots(pose.count, -1);
  std::vector<int> slots;
  std::vector<int> placed_on(pose.count, -1);
  std::vector<bool> hangs_down(pose.count, false);
  for (const Slot& slot : kSlots) {
    const int joint = joint_id(slot.name);
    if (joint >= 0 && joint < pose.count) {
      roots[joint] = joint;
      slots.push_back(joint);
      placed_on[joint] = slot.placed_on ? joint_id(slot.placed_on) : -1;
      hangs_down[joint] = slot.hangs_down;
    }
  }
  // The belt can carry the sheath, or the sheath can hang directly on the spine.
  for (int joint = 0; joint < pose.count; ++joint) {
    const auto parent = pose.parents[joint];
    if (parent != ik::kNoParent && roots[parent] >= 0) {
      roots[joint] = roots[parent];
    }
  }
  // Even when the sword or the far end is on another branch it needs the exact same translation.
  const int sheath = joint_id("LeftWeaponSheath");
  const int tip = joint_id("LeftWeaponEnd");
  const int belt = joint_id("LeftWeaponSecondaryBelt");
  const int hips = joint_id("Hips");
  const ik::QuatT* hips_rest = hips >= 0 && hips < pose.count ? rest(hips) : nullptr;
  const float hips_height = hips_rest ? hips_rest->t[2] : -INFINITY;
  if (sheath >= 0 && sheath < pose.count) {
    for (const int joint : {joint_id("LeftWeaponSlot"), tip}) {
      if (joint >= 0 && joint < pose.count && roots[joint] != roots[sheath]) {
        const int branch = roots[joint];
        std::replace(roots.begin(), roots.end(), branch, roots[sheath]);
      }
    }
  }
  std::vector<WeaponMount> mounts;
  for (int root = 0; root < pose.count; ++root) {
    if (roots[root] != root || pose.parents[root] == ik::kNoParent) {
      continue;
    }
    const int placed = placed_on[root];
    const int body = placed >= 0 && placed < pose.count ? placed : pose.parents[root];
    const ik::QuatT* bind = rest(body);
    if (!bind) {
      continue;
    }
    WeaponMount mount{body, {}, {}, {}, std::vector<WeaponWay>(parts.size()), root};
    for (int joint = 0; joint < pose.count; ++joint) {
      if (roots[joint] == root) {
        mount.carried.push_back(joint);
        const auto above = pose.parents[joint];
        if (above != ik::kNoParent && roots[above] != root) {
          mount.roots.push_back(joint);
        }
      }
    }
    const bool is_scabbard = sheath >= 0 && sheath < pose.count && roots[sheath] == root;
    // The clips swing a man's scabbard when he crouches, so its place is the skeleton's own. The
    // other slots keep still on their body joint: taking them from the pose keeps the retarget's
    // placement, which a woman's skeleton does not know.
    const bool swung_by_clips = is_scabbard && pose.parents[root] == body;
    const auto resting = [&](int joint) {
      const ik::QuatT* own = swung_by_clips ? rest(joint) : nullptr;
      return position(
          own ? *own
              : ik::compose(*bind, ik::relative_to(pose.absolute[body], pose.absolute[joint])));
    };
    for (const int joint : slots) {
      if (roots[joint] == root && joint != tip && joint != belt) {
        mount.held_at.push_back(joint);
      }
    }
    if (is_scabbard) {
      mount.pivot = sheath;
    }
    const Vector3 place = resting(mount.pivot);
    Vector3 end = place;
    float along = kLiesDown;
    if (is_scabbard && tip >= 0 && tip < pose.count) {
      end = resting(tip);
    } else if (hangs_down[root]) {
      end[2] -= kAlongSkirt;
      along = kAlongSkirt;
    }
    for (std::size_t index = 0; index < parts.size(); ++index) {
      const WeaponWay way = hanging_way(parts[index], place, end, along, hips_height);
      mount.ways[index] = {on_axes(bind->q, way.by), on_axes(bind->q, way.turn)};
    }
    if (std::any_of(mount.ways.begin(), mount.ways.end(),
                    [](const WeaponWay& way) { return way.by != Vector3{}; })) {
      mounts.push_back(std::move(mount));
    }
  }
  return mounts;
}

Vector3 WeaponMove::after(const Vector3& place) const {
  const Vector3 off = minus(place, pivot);
  Vector3 turned{};
  animation::arm_ik::rotate(turn.data(), off.data(), turned.data());
  return moved(moved(pivot, turned, 1.0f), by, 1.0f);
}

Vector3 WeaponMove::before(const Vector3& place) const {
  return moved(pivot, on_axes(turn.data(), minus(minus(place, by), pivot)), 1.0f);
}

void WeaponMount::blend(const std::vector<float>& weights) {
  way = {};
  for (std::size_t index = 0; index < ways.size(); ++index) {
    way.by = moved(way.by, ways[index].by, weights[index]);
    way.turn = moved(way.turn, ways[index].turn, weights[index]);
  }
}

WeaponMove WeaponMount::apply(ik::Pose& pose) const {
  WeaponMove move;
  if (way.by == Vector3{}) {
    return move;
  }
  const float* axes = pose.absolute[body].q;
  animation::arm_ik::rotate(axes, way.by.data(), move.by.data());
  move.pivot = position(pose.absolute[pivot]);
  const float angle = length_of(way.turn);
  if (angle > 0.0f) {
    Vector3 about{};
    animation::arm_ik::rotate(axes, way.turn.data(), about.data());
    for (int axis = 0; axis < 3; ++axis) {
      move.turn[axis] = about[axis] * std::sin(angle / 2) / angle;
    }
    move.turn[3] = std::cos(angle / 2);
  }
  for (const int joint : carried) {
    ik::QuatT& now = pose.absolute[joint];
    const Vector3 place = move.after(position(now));
    std::copy(place.begin(), place.end(), now.t);
    ik::multiply(move.turn.data(), now.q, now.q);
  }
  // Everything below the roots keeps its place on them, and with it its swing.
  for (const int root : roots) {
    pose.relative[root] = ik::relative_to(pose.absolute[pose.parents[root]], pose.absolute[root]);
  }
  return move;
}

void bring_hand(ik::Pose& pose, const ik::Chain& arm, const WeaponMount& mount,
                const WeaponMove& move) {
  if (move.by == Vector3{}) {
    return;
  }
  const Vector3 hand = position(pose.absolute[arm.grip]);
  float away = kHandAway;
  for (const int joint : mount.held_at) {
    const Vector3 before = move.before(position(pose.absolute[joint]));
    away = std::min(away, length_of(minus(hand, before)));
  }
  const float share = std::clamp((kHandAway - away) / (kHandAway - kHandOnWeapon), 0.0f, 1.0f);
  if (share <= 0.0f) {
    return;
  }
  const Vector3 to =
      moved(hand, minus(move.after(hand), hand), share * share * (3.0f - 2.0f * share));
  ik::Goal goal;
  std::copy(to.begin(), to.end(), goal.position);
  ik::solve(pose, arm, goal);
}

void leave_weapons_to_joints(const refit::SkinFile& skin, std::vector<PartMoves>& parts) {
  if (std::none_of(parts.begin(), parts.end(),
                   [](const PartMoves& part) { return part.whole_body; })) {
    return;
  }
  std::vector<bool> carried(skin.joints.size());
  for (std::size_t index = 0; index < skin.joints.size(); ++index) {
    const auto& joint = skin.joints[index];
    carried[index] = (joint.parent >= 0 && joint.parent < int(index) && carried[joint.parent]) ||
                     is_slot(joint.name);
  }
  if (std::none_of(carried.begin(), carried.end(), [](bool held) { return held; })) {
    return;
  }
  for (std::size_t vertex = 0; vertex < skin.influences.size(); ++vertex) {
    const refit::Influence& influence = skin.influences[vertex];
    float all = 0.0f;
    float held = 0.0f;
    for (std::size_t k = 0; k < influence.joints.size(); ++k) {
      all += influence.weights[k];
      if (influence.joints[k] < carried.size() && carried[influence.joints[k]]) {
        held += influence.weights[k];
      }
    }
    if (held > 0.0f) {
      for (PartMoves& part : parts) {
        if (part.whole_body) {
          part.moves[vertex] = moved({}, part.moves[vertex], 1.0f - held / all);
        }
      }
    }
  }
}

}  // namespace kcds::runtime::appearance::shape
