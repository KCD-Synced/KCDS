// A worn weapon and the skin of its sheath move as one, from the highest joint they hang on.
// Only the part of a strap held by the body still takes the skin's own move.
//
// Plain data. The animation job reads the parts and owns the mounts for its character.
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../animation/hand_ik.hpp"
#include "over_body.hpp"
#include "shape_layers.hpp"

namespace kcds::runtime::appearance::shape {

struct WeaponPart {
  std::string shape;
  std::shared_ptr<const ShapeFile> file;
  std::size_t part;
};

using WeaponParts = std::vector<WeaponPart>;

WeaponParts weapon_parts(const std::vector<Layer>& layers);

// What a part does to a worn weapon: `by` for all of it, and a turn about its upper end, the
// mouth of its scabbard (an axis as long as the angle in radians).
struct WeaponWay {
  Vector3 by{};
  Vector3 turn{};
};

// The same on the axes of a pose.
struct WeaponMove {
  Vector3 by{};
  Vector3 pivot{};
  std::array<float, 4> turn{0.0f, 0.0f, 0.0f, 1.0f};

  Vector3 after(const Vector3& place) const;
  Vector3 before(const Vector3& place) const;
};

struct WeaponMount {
  // The body joint it keeps its place to.
  int body;
  std::vector<int> roots;
  std::vector<int> carried;
  // The joints among them a hand reaches for: the hilt, the mouth of the scabbard, a bow.
  std::vector<int> held_at;
  // What each whole part does on the axes of `body`, then their weighted sum.
  std::vector<WeaponWay> ways;
  // The joint it turns about.
  int pivot;
  WeaponWay way{};

  void blend(const std::vector<float>& weights);
  WeaponMove apply(animation::hand_ik::Pose& pose) const;
};

// Brings a hand along with a weapon that made `move`. The clips reach for the place the weapon
// has on the game's own body, so the hand moves as far as it is at that place, and not at all away
// from it. Nothing has to know when a weapon is drawn or put away.
void bring_hand(animation::hand_ik::Pose& pose, const animation::hand_ik::Chain& arm,
                const WeaponMount& mount, const WeaponMove& move);

// Once per skeleton and set of layers. Parents precede children in the pose.
std::vector<WeaponMount> weapon_mounts(
    const animation::hand_ik::Pose& pose, const WeaponParts& parts,
    const std::function<int(const char*)>& joint_id,
    const std::function<const animation::hand_ik::QuatT*(int)>& rest);

// After the cloth and anything hanging on it have their final moves.
void leave_weapons_to_joints(const refit::SkinFile& skin, std::vector<PartMoves>& parts);

}  // namespace kcds::runtime::appearance::shape
