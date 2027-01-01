#include "walk_by_view.hpp"

#include <algorithm>
#include <cmath>

#include "look_around.hpp"
#include "walk_direction.hpp"

namespace kcds::runtime::camera::walk_by_view {
namespace {

// The player turns this fast at most (degrees a second), slower over the last degrees: what is left
// after this long is 1/e of it (seconds). They set off once they face the way within this
// (degrees).
constexpr float kTurnSpeed = 720.0f;
constexpr float kTurnSeconds = 0.06f;
constexpr float kSetsOff = 70.0f;
constexpr unsigned kPress = 1;
constexpr unsigned kRelease = 2;

Press press_action = nullptr;
Input input;
bool driving = false;
bool sending_now = false;
// What the game was told: the forward key pressed, the stick pushed.
bool forward_sent = false;
bool stick_sent = false;

void send(const char* action, unsigned mode, float value) {
  sending_now = true;
  press_action(action, mode, value);
  sending_now = false;
}

void send_forward(bool down) {
  if (down != forward_sent) {
    forward_sent = down;
    send("moveforward", down ? kPress : kRelease, down ? 1.0f : 0.0f);
  }
}

void send_stick(float push) {
  if (push > 0.0f || stick_sent) {
    stick_sent = push > 0.0f;
    send("xi_movey", kPress, push);
  }
}

// The keys the player holds now, pressed or let go in the game.
void send_held_keys(unsigned mode) {
  const float value = mode == kPress ? 1.0f : 0.0f;
  const auto key = [&](bool held, const char* action) {
    if (held) {
      send(action, mode, value);
    }
  };
  key(input.forward, "moveforward");
  key(input.back, "moveback");
  key(input.left, "moveleft");
  key(input.right, "moveright");
  if (mode == kRelease) {
    send("xi_movex", kPress, 0.0f);
    send("xi_movey", kPress, 0.0f);
  }
}

}  // namespace

void install(Press press) {
  press_action = press;
}

bool take(const char* action, unsigned mode, float value) {
  return !sending_now && input.take(action, mode, value) && driving;
}

bool sending() {
  return sending_now;
}

void frame(bool wanted, float camera, float player, float seconds, float pixel_turn) {
  if (!press_action || !(pixel_turn > 0.0f) || (!wanted && !driving)) {
    return;
  }
  if (!wanted) {
    send_forward(false);
    send_stick(0.0f);
    driving = false;
    send_held_keys(kPress);
    return;
  }
  if (!driving) {
    send_held_keys(kRelease);
    driving = true;
  }
  const Direction way = direction_of(input);
  if (!(way.push > 0.0f)) {
    send_forward(false);
    send_stick(0.0f);
    return;
  }
  const float off = look_around::turn(player, camera + way.turn);
  const float most = kTurnSpeed * seconds;
  const float step = std::clamp(off * (1.0f - std::exp(-seconds / kTurnSeconds)), -most, most);
  // To the right positive.
  send("rotateyaw", kPress, -step / pixel_turn);
  const bool walks = forward_sent || stick_sent || std::fabs(off) < kSetsOff;
  send_forward(walks && way.keys);
  send_stick(walks && !way.keys ? way.push : 0.0f);
}

void forget_keys() {
  input = {};
}

}  // namespace kcds::runtime::camera::walk_by_view
