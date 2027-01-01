// How far the third-person camera may look up and down. The game turns the view about its x axis
// with no limit: past straight up or down the world is upside down. Pure; the camera
// (third_person.cpp) limits each view before it places itself. A view is the game's quaternion
// x, y, z, w, whose forward is its y axis.
#pragma once

#include <algorithm>
#include <cmath>

namespace kcds::runtime::camera::view_tilt {

// The farthest from level, either way (radians; 70 degrees).
inline constexpr float kLimit = 1.22f;

// Sets the view that looks `yaw` about the up axis (rising to the left) and `tilt` up from level.
inline void look(float yaw, float tilt, float* rotation) {
  const float sin_yaw = std::sin(yaw * 0.5f);
  const float cos_yaw = std::cos(yaw * 0.5f);
  const float sin_tilt = std::sin(tilt * 0.5f);
  const float cos_tilt = std::cos(tilt * 0.5f);
  // (0, 0, sin_yaw, cos_yaw) · (sin_tilt, 0, 0, cos_tilt)
  rotation[0] = cos_yaw * sin_tilt;
  rotation[1] = sin_yaw * sin_tilt;
  rotation[2] = sin_yaw * cos_tilt;
  rotation[3] = cos_yaw * cos_tilt;
}

// The tilt to keep after one move of the mouse took it from `before` to `after`: `after` itself, or
// the limit on the side the mouse went to. A fast pull passes half a circle, where `after` reads as
// the opposite side, so the shorter way round from `before` says which side it was.
inline float after_mouse(float before, float after) {
  constexpr float kCircle = 2.0f * 3.14159265f;
  const float reached = before + std::remainder(after - before, kCircle);
  return std::abs(reached) <= kLimit ? after : std::copysign(kLimit, reached);
}

// Brings a view past the limit back to it, with the heading kept; any other view stays as it is.
// The heading comes from the view's right side, which does not turn round past straight down.
inline void limit(float* rotation) {
  const float x = rotation[0];
  const float y = rotation[1];
  const float z = rotation[2];
  const float w = rotation[3];
  const float yaw = std::atan2(2.0f * (x * y + z * w), 1.0f - 2.0f * (y * y + z * z));
  const float forward_x = 2.0f * (x * y - z * w);
  const float forward_y = 1.0f - 2.0f * (x * x + z * z);
  const float forward_z = 2.0f * (y * z + x * w);
  // Negative while the view is upside down.
  const float ahead = forward_y * std::cos(yaw) - forward_x * std::sin(yaw);
  const float tilt = std::atan2(forward_z, ahead);
  if (std::abs(tilt) > kLimit) {
    look(yaw, std::clamp(tilt, -kLimit, kLimit), rotation);
  }
}

}  // namespace kcds::runtime::camera::view_tilt
