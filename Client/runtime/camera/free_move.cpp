#include "free_move.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>

#include "camera_setting.hpp"
#include "free_look.hpp"
#include "free_move_steps.hpp"
#include "mouse_turn.hpp"

namespace kcds::runtime::camera::free_move {
namespace {

constexpr const char* kForward = "moveforward";
constexpr const char* kTurn = "rotateyaw";
constexpr const char* kStickActions[] = {"xi_movex", "xi_movey", "xi_rotateyaw"};
constexpr float kStickMoved = 0.15f;
constexpr unsigned kPressed = 1;
constexpr unsigned kReleased = 2;
// The longest frame a turn is worked out for (seconds).
constexpr double kLongestFrame = 0.1;

using Clock = std::chrono::steady_clock;

Press press_action = nullptr;
Logger log_line = nullptr;
Allowed server_allows = Allowed::Peace;
// The movement keys the player holds, kept while free movement is off too, so it can take over in
// the middle of a walk.
Keys keys;
bool active = false;
// Whether the forward action is held down for the body now.
bool walking = false;
// A controller's stick moved last, not the mouse or a movement key.
bool stick_used = false;
// Set while this module presses actions itself.
bool pressing = false;
// The camera's heading (degrees), and the headings the third person was left with.
double heading = 0;
std::optional<Left> left;
// Where the game looked last, in either person. A standing body lags behind it.
std::optional<double> game_heading;
// The game was turned to the camera at the end, and shows that from its second view on: the first
// keeps the camera's heading.
bool turn_on_its_way = false;
// The degrees a rotateyaw value of 1 turns by, read again every frame.
double turn_unit = 1;
Clock::time_point last_frame;

void press(const char* action, unsigned mode, float value) {
  pressing = true;
  press_action(action, mode, value);
  pressing = false;
}

// Turns the body by so many degrees to the left.
void turn_body(double degrees) {
  if (degrees != 0) {
    press(kTurn, kPressed, float(-degrees / turn_unit));
  }
}

void walk(bool on) {
  if (on != walking) {
    walking = on;
    press(kForward, on ? kPressed : kReleased, on ? 1.0f : 0.0f);
  }
}

// Presses or releases in the game every movement key the player holds.
void hand_keys(bool to_game) {
  const char* const actions[] = {"moveforward", "moveback", "moveleft", "moveright"};
  for (const char* action : actions) {
    if (*key_of(keys, action)) {
      press(action, to_game ? kPressed : kReleased, to_game ? 1.0f : 0.0f);
    }
  }
}

// The game's heading, or the body's before the first view.
double game_looks_along(void* body) {
  return game_heading ? *game_heading : free_look::heading_of(body);
}

void begin(void* body) {
  active = true;
  turn_on_its_way = false;
  heading = heading_to_begin(left, game_looks_along(body));
  left.reset();
  hand_keys(false);
  walking = false;
  double way = 0;
  if (way_of(keys, way)) {
    // Taken over in the middle of a walk: it goes on without a stop.
    walk(true);
  }
  if (log_line) {
    log_line("CAMERA free movement on, view heading %.1f", heading);
  }
}

// body: the player turns to where the camera looks, so the view does not jump; null leaves them.
void end(void* body) {
  active = false;
  walk(false);
  if (body) {
    turn_body(turn_between(game_looks_along(body), heading));
    turn_on_its_way = true;
  }
  hand_keys(true);
  if (log_line) {
    log_line("CAMERA free movement off");
  }
}

bool stick_action(const char* action) {
  for (const char* stick : kStickActions) {
    if (std::strcmp(action, stick) == 0) {
      return true;
    }
  }
  return false;
}

}  // namespace

void install(Press press, Logger logger) {
  press_action = press;
  log_line = logger;
}

void set_allowed(Allowed allowed) {
  server_allows = allowed;
}

void frame(void* body, bool third_person, Fit fit, bool keys_heard) {
  const Clock::time_point now = Clock::now();
  const double seconds =
      std::clamp(std::chrono::duration<double>(now - last_frame).count(), 0.0, kLongestFrame);
  last_frame = now;
  if (!keys_heard) {
    // A key let go meanwhile is not heard.
    keys = Keys{};
  }
  if (!press_action || !body) {
    return;
  }
  turn_unit = degrees_per_mouse_unit();
  const bool run = third_person && setting::choices().free_movement &&
                   may_move_freely(fit, server_allows) && !stick_used;
  if (run != active) {
    if (run) {
      begin(body);
    } else {
      if (!third_person) {
        left = Left{heading, game_looks_along(body)};
      }
      end(fit == Fit::Taken ? nullptr : body);
    }
  }
  if (!active) {
    if (third_person) {
      // The camera follows the body here: its earlier heading is out of date.
      left.reset();
    }
    return;
  }
  const Step next = step(keys, heading, free_look::heading_of(body), seconds);
  turn_body(next.turn);
  walk(next.walk);
}

bool take_action(const char* action, unsigned mode, float value, bool blocked) {
  if (pressing) {
    return false;
  }
  if (stick_action(action)) {
    if (!blocked && std::fabs(value) > kStickMoved) {
      stick_used = true;
    }
    return false;
  }
  if (std::strcmp(action, kTurn) == 0) {
    if (blocked) {
      return false;
    }
    if (value != 0.0f) {
      stick_used = false;
    }
    if (active) {
      heading = std::remainder(heading - double(value) * turn_unit, 360.0);
    }
    return active;
  }
  bool* key = key_of(keys, action);
  if (!key) {
    return false;
  }
  if (mode == kReleased) {
    const bool was_held = *key;
    *key = false;
    // The release of a key pressed before free movement heard of it still reaches the game.
    return active && was_held;
  }
  if (blocked) {
    return false;
  }
  *key = true;
  stick_used = false;
  return active;
}

void hear_view(double heading_of_game) {
  game_heading = heading_of_game;
  turn_on_its_way = false;
}

double view_heading(double heading_of_game) {
  const bool keep = active || turn_on_its_way;
  hear_view(heading_of_game);
  return keep ? heading : heading_of_game;
}

void reset() {
  server_allows = Allowed::Peace;
  keys = Keys{};
  left.reset();
  game_heading.reset();
  turn_on_its_way = false;
  active = false;
  walking = false;
  stick_used = false;
}

}  // namespace kcds::runtime::camera::free_move
