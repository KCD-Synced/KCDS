// How far the game turns the local player for its action rotateyaw. The action's value is in the
// mouse's units, not degrees: the game multiplies it by the player's own mouse sensitivity.
#pragma once

namespace kcds::runtime::camera {

// The degrees to the right a rotateyaw value of 1 turns the player by now. Engine thread.
double degrees_per_mouse_unit();

}  // namespace kcds::runtime::camera
