// Free movement's arithmetic (free_move.hpp): the way the held movement keys ask for, seen from the
// camera, and how the body gets there. Pure. Headings are in degrees from +Y, rising to the left.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>

namespace kcds::runtime::camera::free_move {

// How the body turns to its way: at most this fast (degrees a second), and the last of it by this
// share of what is left a second, so it eases in instead of stopping dead.
inline constexpr double kTurnRate = 720;
inline constexpr double kTurnEase = 14;

// When the server lets players move freely: never, out of combat, or in combat too.
enum class Allowed : std::uint8_t { Off = 0, Peace = 1, Always = 2 };

// What the local player's body does now.
enum class Fit {
  Free,
  // It fights: a weapon is drawn, or the game has it in its combat mode.
  Fighting,
  // Something else moves it (a horse, a cart, a ladder, a script's clip or camera) or turns it (the
  // opponent it is locked on), or a script holds its keys off.
  Taken,
};

inline bool may_move_freely(Fit fit, Allowed allowed) {
  switch (fit) {
    case Fit::Free:
      return allowed != Allowed::Off;
    case Fit::Fighting:
      return allowed == Allowed::Always;
    case Fit::Taken:
      break;
  }
  return false;
}

// The movement keys held.
struct Keys {
  bool forward = false;
  bool back = false;
  bool left = false;
  bool right = false;
};

// The key of a movement action of the game, null for any other action.
inline bool* key_of(Keys& keys, const char* action) {
  if (std::strcmp(action, "moveforward") == 0) {
    return &keys.forward;
  }
  if (std::strcmp(action, "moveback") == 0) {
    return &keys.back;
  }
  if (std::strcmp(action, "moveleft") == 0) {
    return &keys.left;
  }
  if (std::strcmp(action, "moveright") == 0) {
    return &keys.right;
  }
  return nullptr;
}

// The way the keys ask for, from straight ahead of the camera; false when none is held or they
// cancel each other out.
inline bool way_of(const Keys& keys, double& degrees) {
  const int ahead = int(keys.forward) - int(keys.back);
  const int left = int(keys.left) - int(keys.right);
  if (ahead == 0 && left == 0) {
    return false;
  }
  degrees = std::atan2(double(left), double(ahead)) * 180 / 3.14159265358979323846;
  return true;
}

// The shortest turn from one heading to another, from -180 to 180.
inline double turn_between(double from, double to) {
  return std::remainder(to - from, 360.0);
}

// The two headings when the third person was left: the one the camera showed, and the game's own
// before the body was turned to it.
struct Left {
  double shown = 0;
  double game = 0;
};

// The camera's heading when free movement begins. It is the one the game looks along, but a game
// that still looks where it did did not take the turn to the camera (it hears none under its
// menus): then the camera goes on from where it was.
inline double heading_to_begin(const std::optional<Left>& left, double game_heading) {
  // The first person sways a little by itself.
  constexpr double kSameHeading = 3;
  const bool turn_not_taken =
      left && std::fabs(turn_between(left->game, game_heading)) < kSameHeading;
  return turn_not_taken ? left->shown : game_heading;
}

// What the body does this frame: its turn, and whether it walks ahead.
struct Step {
  double turn = 0;
  bool walk = false;
};

// The body sets off with the key and turns while it walks, so the key answers at once.
inline Step step(const Keys& keys, double view_heading, double body_heading, double seconds) {
  double way = 0;
  if (!way_of(keys, way)) {
    return {};
  }
  const double off = turn_between(body_heading, view_heading + way);
  const double most = kTurnRate * seconds;
  return {std::clamp(off * (1 - std::exp(-kTurnEase * seconds)), -most, most), true};
}

}  // namespace kcds::runtime::camera::free_move
