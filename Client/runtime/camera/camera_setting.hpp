// The player's own choices for the third-person camera (Settings > KCDS, saved in
// %LOCALAPPDATA%\KCDS\camera.json): what the mouse wheel does, how far behind them the camera goes,
// past which shoulder it looks, and whether they move freely under it (free_move.hpp). The server's
// limits hold over them (third_person.hpp). Until the player sets a distance the camera goes as far
// as the server lets it. Engine thread.
#pragma once

#include "view_steps.hpp"

namespace kcds::runtime::camera::setting {

struct Choices {
  view_steps::Limits limits{view_steps::Wheel::Full, view_steps::kMostFarthest};
  view_steps::Side side = view_steps::Side::Right;
  bool free_movement = false;
};

Choices choices();
// Saves them and applies them at once.
void set(const Choices& choices);

}  // namespace kcds::runtime::camera::setting
