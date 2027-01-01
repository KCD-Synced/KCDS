// The F5 key's steps through the views: the first person, then the third person close behind the
// shoulder, farther, and farthest, then the first person again. Where the server forces the third
// person, the key steps through the three distances only. Pure; the camera (third_person.cpp)
// keeps the step and places the camera at its distance. The mouse wheel moves the camera between
// and past the steps.
#pragma once

#include <algorithm>
#include <cstdint>

namespace kcds::runtime::camera::view_steps {

// 0 is the first person; 1 to kThirdPersonSteps the third person, nearest first.
inline constexpr int kThirdPersonSteps = 3;

// The step a third person the key did not bring stands at (a game screen closing, the server
// forcing it, a script letting it go): the middle one.
inline constexpr int kUsualStep = 2;

// How far behind the point over the shoulders the camera stands at steps 1 to 3 (metres).
inline constexpr float kDistances[kThirdPersonSteps] = {1.5f, 2.4f, 4.0f};

// The step after a press of the key at `step`. `first_person_allowed`: false while the server
// forces the third person.
inline int next(int step, bool first_person_allowed) {
  if (step < 0 || step >= kThirdPersonSteps) {
    return first_person_allowed ? 0 : 1;
  }
  return step + 1;
}

// The camera's distance at `step`; the usual step's for the first person or a step out of range.
inline float distance(int step) {
  if (step < 1 || step > kThirdPersonSteps) {
    return kDistances[kUsualStep - 1];
  }
  return kDistances[step - 1];
}

// The wheel's nearest place (metres behind the point over the shoulders), and its notch.
inline constexpr float kWheelNearest = 1.0f;
inline constexpr float kWheelNotch = 0.5f;

// What the mouse wheel does: nothing, moves the third person nearer and farther, or goes between
// the first and the third person too. Each does all the ones before it do.
enum class Wheel : std::uint8_t { Off = 0, Distance = 1, Full = 2 };

// How far behind the player the camera may be put, by default no farther than the key goes, and the
// most anyone may ask for (metres).
inline constexpr float kUsualFarthest = kDistances[kThirdPersonSteps - 1];
inline constexpr float kMostFarthest = 12.0f;
// The least a player may choose as their own farthest place: the wheel still has two notches there.
inline constexpr float kPlayerLeastFarthest = kWheelNearest + 2 * kWheelNotch;

struct Limits {
  Wheel wheel = Wheel::Full;
  float farthest = kUsualFarthest;
};

// The server's limits and the player's own together: neither goes past the other.
inline Limits narrower(const Limits& server, const Limits& player) {
  return {(std::min)(server.wheel, player.wheel), (std::min)(server.farthest, player.farthest)};
}

// The camera's distance after the wheel turned `notches` (away from the player positive: nearer),
// 0 for the first person. From the first person a notch back starts at the nearest distance; a
// notch past the nearest one goes to the first person. Both only with the wheel's full reach.
inline float after_wheel(float distance_now, int notches, const Limits& limits) {
  const bool first_person = distance_now <= 0.0f;
  const Wheel needed = first_person ? Wheel::Full : Wheel::Distance;
  if (notches == 0 || limits.wheel < needed || (first_person && notches > 0)) {
    return distance_now;
  }
  if (first_person) {
    return (std::min)(kWheelNearest + kWheelNotch * float(-notches - 1), limits.farthest);
  }
  const float wanted = distance_now - kWheelNotch * float(notches);
  if (wanted >= kWheelNearest) {
    return (std::min)(wanted, limits.farthest);
  }
  // The nearest place first: only a turn from there leaves the third person.
  const bool leaves = distance_now <= kWheelNearest && limits.wheel == Wheel::Full;
  return leaves ? 0.0f : kWheelNearest;
}

// Which side of the player the camera looks past. The values are kept in the player's settings.
enum class Side { Right = 0, Left = 1, Middle = 2 };

// How far right of the player, of the usual distance to that side.
inline float side_share(Side side) {
  return side == Side::Right ? 1.0f : side == Side::Left ? -1.0f : 0.0f;
}

}  // namespace kcds::runtime::camera::view_steps
