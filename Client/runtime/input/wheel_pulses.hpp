// The mouse wheel as two keys: each notch is one press, down at one step and up at the next, so
// what waits for a key's press or release gets both for every notch.
#pragma once

#include <algorithm>
#include <cstdint>

namespace kcds::runtime::input {

class WheelPulses {
 public:
  // One notch of a common wheel (WHEEL_DELTA); a fine-step wheel turns it in parts.
  static constexpr std::int64_t kNotch = 120;
  // Notches kept for the next steps; a longer spin does not go on firing after the wheel stopped.
  static constexpr std::int64_t kMostWaiting = 5;

  // turned: all the wheel turned so far (away from the player positive). open: whether presses
  // count now; what is turned while they do not is dropped.
  void step(std::int64_t turned, bool open) {
    const std::int64_t moved = started_ ? turned - seen_ : 0;
    started_ = true;
    seen_ = turned;
    if (!open) {
      rest_ = 0;
      waiting_ = 0;
      down_ = 0;
      return;
    }
    // Turning back drops what still waits the other way.
    if ((moved > 0 && (rest_ < 0 || waiting_ < 0)) || (moved < 0 && (rest_ > 0 || waiting_ > 0))) {
      rest_ = 0;
      waiting_ = 0;
    }
    rest_ += moved;
    const std::int64_t notches = rest_ / kNotch;
    rest_ -= notches * kNotch;
    waiting_ = std::clamp(waiting_ + notches, -kMostWaiting, kMostWaiting);
    if (down_ != 0) {
      down_ = 0;  // the release between two notches
    } else if (waiting_ > 0) {
      down_ = 1;
      --waiting_;
    } else if (waiting_ < 0) {
      down_ = -1;
      ++waiting_;
    }
  }

  bool up() const {
    return down_ > 0;
  }
  bool down() const {
    return down_ < 0;
  }

 private:
  bool started_ = false;
  std::int64_t seen_ = 0;
  std::int64_t rest_ = 0;
  std::int64_t waiting_ = 0;
  int down_ = 0;
};

}  // namespace kcds::runtime::input
