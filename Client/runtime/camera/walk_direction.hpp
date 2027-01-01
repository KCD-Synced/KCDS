// Which way the movement keys and the controller's stick point, seen from the camera. Pure.
#pragma once

#include <cmath>
#include <cstring>

namespace kcds::runtime::camera::walk_by_view {

struct Input {
  bool forward = false;
  bool back = false;
  bool left = false;
  bool right = false;
  // The stick, -1 to 1: to the right and forward positive.
  float stick_x = 0.0f;
  float stick_y = 0.0f;

  // Takes a movement action (mode 2 is a release); false when it is another action.
  bool take(const char* action, unsigned mode, float value) {
    const bool down = mode != 2;
    if (std::strcmp(action, "moveforward") == 0) {
      forward = down;
    } else if (std::strcmp(action, "moveback") == 0) {
      back = down;
    } else if (std::strcmp(action, "moveleft") == 0) {
      left = down;
    } else if (std::strcmp(action, "moveright") == 0) {
      right = down;
    } else if (std::strcmp(action, "xi_movex") == 0) {
      stick_x = down ? value : 0.0f;
    } else if (std::strcmp(action, "xi_movey") == 0) {
      stick_y = down ? value : 0.0f;
    } else {
      return false;
    }
    return true;
  }
};

struct Direction {
  // From where the camera looks, in degrees, to the left positive.
  float turn = 0.0f;
  // How far the stick is pushed, 0 to 1; 1 for the keys, and 0 for nowhere.
  float push = 0.0f;
  bool keys = false;
};

// The stick's rest in the middle.
inline constexpr float kStickRest = 0.15f;

inline Direction direction_of(const Input& input) {
  constexpr float kDegrees = 180.0f / 3.14159265f;
  const float x = float(input.right) - float(input.left);
  const float y = float(input.forward) - float(input.back);
  if (x != 0.0f || y != 0.0f) {
    return {std::atan2(-x, y) * kDegrees, 1.0f, true};
  }
  const float push = std::hypot(input.stick_x, input.stick_y);
  if (!(push > kStickRest)) {
    return {};
  }
  return {std::atan2(-input.stick_x, input.stick_y) * kDegrees, std::fmin(push, 1.0f), false};
}

}  // namespace kcds::runtime::camera::walk_by_view
