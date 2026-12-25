#pragma once

namespace kcds::runtime::animation::female_retarget {

// How much closer to her body than on a man the quiver hangs (metres). At the male offset from her
// hips it hung a hand's width off her narrower hip, in the air beside her arm; moved in by this it
// rests on her hip, as it rests on his.
inline constexpr float kQuiverInward = 0.06f;

// How much farther behind her the quiver hangs (metres): just behind her arm, so her hand does not
// go into it. Much farther back (0.07) it stood off her bottom when seen from the side.
inline constexpr float kQuiverBehind = 0.02f;

// The male quiver joint's place moved for her, in the character's space (x across the body, y
// forward, z up): kQuiverInward towards the joint it hangs from (`anchor`), kQuiverBehind back, no
// lower or higher.
inline void place_quiver(const float anchor[3], float joint[3]) {
  const float side = joint[0] >= anchor[0] ? 1.0f : -1.0f;
  joint[0] -= side * kQuiverInward;
  joint[1] -= kQuiverBehind;
}

}  // namespace kcds::runtime::animation::female_retarget
