// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "third_person_tick.hpp"

#include <cstdlib>

#include "../architect/local_mode.hpp"
#include "../branding/runtime_branding.hpp"
#include "../chat/chat_overlay.hpp"
#include "../core/log.hpp"
#include "../crafting/alchemy.hpp"
#include "../crafting/grinding.hpp"
#include "../crafting/smithing.hpp"
#include "../dialogue/dialogue_list.hpp"
#include "../input/input_gate.hpp"
#include "../input/resource_input.hpp"
#include "../interactions/world_interactions.hpp"
#include "../noclip/free_camera.hpp"
#include "../props/placer.hpp"
#include "../weapons/weapon_set.hpp"
#include "camera_shot.hpp"
#include "photo_mode.hpp"
#include "third_person.hpp"
#include "walk_by_view.hpp"

namespace kcds::game_client {
namespace {

namespace camera = kcds::runtime::camera;

// The game's screens and its crafting minigames are drawn for the first person.
bool game_screen_open() {
  const bool open = game_menu_open() || kcds::runtime::crafting::alchemy::own_running() ||
                    kcds::runtime::crafting::smithing::own_running() ||
                    kcds::runtime::crafting::grinding::own_running();
  static bool logged = false;
  if (open != logged) {
    logged = open;
    log("CAMERA game screen %s (menu=%u)", open ? "open" : "closed", unsigned(game_menu_open()));
  }
  return open;
}

// Whether a scripted shot, NoClip or the photo mode films instead of the player's camera.
bool other_camera() {
  return camera::shot_active() || kcds::runtime::noclip::active() || camera::photo_mode_open();
}

bool something_else_has_wheel() {
  return kcds::runtime::input::wheel_wanted_by_runtime() ||
         kcds::runtime::interactions::takes_wheel() || kcds::runtime::dialogue::showing() ||
         kcds::runtime::props::placer::active() ||
         kcds::runtime::architect::local_mode::editor_shown();
}

// The whole notches the mouse wheel turned for the camera; 0, and the turn dropped, while the
// wheel is not the camera's.
int wheel_notches(bool camera_has_wheel) {
  static int rest = 0;
  const int turned = kcd2s::native_chat::take_camera_wheel();
  if (!camera_has_wheel) {
    rest = 0;
    return 0;
  }
  rest += turned;
  const int notches = rest / WHEEL_DELTA;
  rest -= notches * WHEEL_DELTA;
  return notches;
}

// The camera turns round the player as fast as the game's own view turns: a 300th of the player's
// mouse sensitivity in degrees a pixel (0.12 at 36, measured), and upside down with their inverted
// mouse.
void set_turn_scale() {
  const auto setting = [](const char* name) {
    return std::strtof(kcds::runtime::branding::cvar_value(name).c_str(), nullptr);
  };
  constexpr float kUsualSensitivity = 36.0f;
  const float sensitivity = setting("cl_sensitivity");
  const float degrees = (sensitivity > 0.0f ? sensitivity : kUsualSensitivity) / 300.0f;
  camera::third_person::set_turn_scale(degrees,
                                       setting("cl_invertMouse") != 0.0f ? -degrees : degrees);
}

}  // namespace

void tick_third_person() {
  DWORD foreground_pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &foreground_pid);
  const bool foreground = foreground_pid == GetCurrentProcessId();
  const bool screen_open = game_screen_open();
  const bool has_wheel = foreground && !camera_mouse_blocked() && !page_over_world.load() &&
                         !screen_open && !other_camera() && !something_else_has_wheel();
  const bool key_free =
      foreground && !ui_owns_input() && !page_over_world.load() && !screen_open && !other_camera();
  camera::third_person::look_around(key_free, key_free && !camera_mouse_blocked(),
                                    kcds::runtime::weapons::set::drawn(local_combat_actor.load()));
  if (!foreground) {
    camera::walk_by_view::forget_keys();
  }
  camera::third_person::walk_by_camera(key_free && !local_rider_seated.load() &&
                                       !kcds::runtime::dialogue::showing());
  if (camera::third_person::looking_round()) {
    set_turn_scale();
  }
  camera::third_person::frame(foreground, ui_owns_input() || page_over_world.load(), screen_open,
                              wheel_notches(has_wheel));
}

}  // namespace kcds::game_client
