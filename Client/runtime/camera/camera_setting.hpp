// The player's own limits of the third-person camera (Settings > KCDS, saved in
// %LOCALAPPDATA%\KCDS\camera.json): what the mouse wheel does and how far behind them the camera
// goes. The server's limits hold over them (third_person.hpp). Until the player sets a distance the
// camera goes as far as the server lets it. Engine thread.
#pragma once

#include "view_steps.hpp"

namespace kcds::runtime::camera::setting {

view_steps::Limits limits();
// Saves them and applies them at once.
void set_limits(const view_steps::Limits& limits);

}  // namespace kcds::runtime::camera::setting
