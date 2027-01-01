// Looking around in the third person: while it is on the mouse turns the camera round the
// player and the body keeps its heading, so players see themselves from the front. Turned off, the
// camera swings back behind the body. Pure; the camera (third_person.cpp) gives it the mouse's
// turn and the game's own view.
//
// Angles in degrees: a heading from +Y rising to the left, a pitch from level rising up.
#pragma once

#include <algorithm>
#include <cmath>

namespace kcds::runtime::camera::look_around {

// How far the camera looks down and up.
inline constexpr float kLowest = -70.0f;
inline constexpr float kHighest = 60.0f;
// The swing back: what is left of the turn after this long is 1/e of it (seconds), and it ends
// below this (degrees).
inline constexpr float kSwingSeconds = 0.09f;
inline constexpr float kSwingEnds = 0.3f;

struct Angles {
  float yaw = 0.0f;
  float pitch = 0.0f;
};

// The shortest way from one heading to another.
inline float turn(float from, float to) {
  return std::remainder(to - from, 360.0f);
}

class View {
 public:
  // Whether the camera is off the game's own view: on, or on its way back.
  bool active() const {
    return active_;
  }

  // How much of the look is left: 1 while on, falling to 0 on the way back.
  float share() const {
    return active_ ? share_ : 0.0f;
  }

  // One frame. on: whether it is; game: where the game's own view looks; mouse: its turn since the
  // last frame (to the left and up positive). Where the camera looks now.
  Angles step(bool on, const Angles& game, const Angles& mouse, float seconds) {
    if (on) {
      if (!active_) {
        active_ = true;
        now_ = game;
      }
      share_ = 1.0f;
      now_.yaw += mouse.yaw;
      now_.pitch = std::clamp(now_.pitch + mouse.pitch, kLowest, kHighest);
      return now_;
    }
    if (!active_) {
      return game;
    }
    const float left = std::exp(-(std::max)(seconds, 0.0f) / kSwingSeconds);
    share_ *= left;
    const float yaw_left = turn(game.yaw, now_.yaw) * left;
    const float pitch_left = (now_.pitch - game.pitch) * left;
    now_ = {game.yaw + yaw_left, game.pitch + pitch_left};
    if (std::fabs(yaw_left) < kSwingEnds && std::fabs(pitch_left) < kSwingEnds) {
      active_ = false;
      return game;
    }
    return now_;
  }

  // Where the camera looked in the last frame; only while active.
  const Angles& now() const {
    return now_;
  }

  void reset() {
    active_ = false;
  }

 private:
  bool active_ = false;
  float share_ = 0.0f;
  Angles now_;
};

}  // namespace kcds::runtime::camera::look_around
