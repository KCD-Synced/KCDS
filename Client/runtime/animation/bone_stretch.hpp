// Longer or shorter bones in a pose (Player.setModelShape's `lengths`): a joint goes further from
// its parent along the bone between them, and what hangs from it goes along. The joints beside it
// (the rolls of an arm, a strap) go by as much of it as they lie along the bone. No joint turns, so
// a body moves as its clip has it.
//
// Poses as hand_ik.hpp has them. Portable: the unit test builds it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "hand_ik.hpp"

namespace kcds::runtime::animation::bone_stretch {

// The bone that ends at `joint` gets longer by this share of its length.
struct Stretch {
  int joint = -1;
  float share = 0.0f;
};

// How far along the way from 0 to `end` the point `at` lies, 0 to 1.
inline float along(const float at[3], const float end[3]) {
  const float length = arm_ik::dot(end, end);
  return length > 1e-8f ? std::clamp(arm_ik::dot(at, end) / length, 0.0f, 1.0f) : 0.0f;
}

// `pose.parents` names every joint's parent before it.
inline void apply(hand_ik::Pose& pose, const std::vector<Stretch>& stretches) {
  std::vector<hand_ik::QuatT> before(pose.relative, pose.relative + pose.count);
  const auto stretched = [&](int joint) {
    return std::any_of(stretches.begin(), stretches.end(),
                       [joint](const Stretch& one) { return one.joint == joint; });
  };
  for (const Stretch& one : stretches) {
    const std::uint16_t parent = pose.parents[one.joint];
    if (parent == hand_ik::kNoParent) {
      continue;
    }
    const float* bone = before[std::size_t(one.joint)].t;
    for (int beside = 0; beside < pose.count; ++beside) {
      if (pose.parents[beside] != parent || (beside != one.joint && stretched(beside))) {
        continue;
      }
      const float share = one.share * along(before[std::size_t(beside)].t, bone);
      for (int axis = 0; axis < 3; ++axis) {
        pose.relative[beside].t[axis] += share * bone[axis];
      }
    }
  }
  for (int joint = 0; joint < pose.count; ++joint) {
    if (pose.parents[joint] != hand_ik::kNoParent) {
      pose.absolute[joint] =
          hand_ik::compose(pose.absolute[pose.parents[joint]], pose.relative[joint]);
    }
  }
}

}  // namespace kcds::runtime::animation::bone_stretch
