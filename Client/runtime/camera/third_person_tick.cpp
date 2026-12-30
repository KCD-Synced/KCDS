// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "third_person_tick.hpp"

#include <algorithm>
#include <iterator>

#include "../animation/player_animation.hpp"
#include "../architect/local_mode.hpp"
#include "../carts/placed_carts.hpp"
#include "../chat/chat_overlay.hpp"
#include "../combat/combat_identity.hpp"
#include "../core/game_layouts.hpp"
#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "../crafting/alchemy.hpp"
#include "../crafting/grinding.hpp"
#include "../crafting/smithing.hpp"
#include "../dialogue/dialogue_list.hpp"
#include "../input/input_gate.hpp"
#include "../input/resource_input.hpp"
#include "../interactions/world_interactions.hpp"
#include "../knockout/knockout.hpp"
#include "../noclip/free_camera.hpp"
#include "../npcs/native_npcs.hpp"
#include "../props/placer.hpp"
#include "../riding/rider_diagnostics.hpp"
#include "../weapons/weapon_set.hpp"
#include "camera_shot.hpp"
#include "free_look.hpp"
#include "free_move.hpp"
#include "photo_mode.hpp"
#include "third_person.hpp"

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

bool on_ladder(void* actor) {
  return slot<bool(__fastcall*)(void*)>(actor, kActorIsOnLadder)(actor);
}

// The combat controller of an actor's combat movement.
constexpr std::size_t kCombatController = 1104;

// Whether the local player is locked on an opponent: the game keeps the body turned to them.
bool locked_on_opponent(void* actor) {
  auto* movement = *reinterpret_cast<std::uint8_t**>(static_cast<std::uint8_t*>(actor) +
                                                     kcds::layouts::Actor::kCombat);
  auto* controller =
      movement ? *reinterpret_cast<std::uint8_t**>(movement + kCombatController) : nullptr;
  return controller && controller[kHardLockFlag] != 0;
}

// Whether they fight, with bare hands too.
bool fighting(void* actor) {
  namespace npcs = kcds::runtime::npcs;
  return kcds::runtime::weapons::set::drawn(actor) ||
         npcs::observe_combat_mode(actor, npc_combat_mode).mode == npcs::CombatMode::Active;
}

// Whether a resource holds off an action free movement hears or presses (Controls.blockAction).
bool script_holds_movement() {
  const char* const actions[] = {"rotateyaw", "moveforward", "moveback", "moveleft", "moveright"};
  return std::any_of(std::begin(actions), std::end(actions), kcds::runtime::input::action_disabled);
}

// Whether the local player's body may turn and walk by the camera.
camera::free_move::Fit free_movement_fit(void* actor) {
  using Fit = camera::free_move::Fit;
  const bool carried = local_rider_mounted.load() || kcds::runtime::carts::placed::local_held() ||
                       kcds::runtime::carts::placed::local_climbing_off() || on_ladder(actor);
  const bool lying = kcds::runtime::knockout::knocked_out() || kcds::runtime::knockout::fainted();
  if (carried || lying || locked_on_opponent(actor) || script_holds_movement() || other_camera() ||
      camera::free_look::active() || kcds::runtime::player_animation::plays_on_body_running()) {
    return Fit::Taken;
  }
  return fighting(actor) ? Fit::Fighting : Fit::Free;
}

}  // namespace

void tick_third_person() {
  DWORD foreground_pid = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &foreground_pid);
  const bool foreground = foreground_pid == GetCurrentProcessId();
  const bool screen_open = game_screen_open();
  const bool keys_heard = foreground && !game_actions_blocked() && !page_over_world.load();
  const bool has_wheel = foreground && !camera_mouse_blocked() && !page_over_world.load() &&
                         !screen_open && !other_camera() && !something_else_has_wheel();
  camera::third_person::frame(foreground, ui_owns_input() || page_over_world.load(), screen_open,
                              wheel_notches(has_wheel));
  auto* actor = static_cast<std::uint8_t*>(local_combat_actor.load());
  if (!actor) {
    return;
  }
  void* body = *reinterpret_cast<void**>(actor + kcds::layouts::Actor::kEntity);
  camera::free_move::frame(body, camera::third_person::in_third_person(), free_movement_fit(actor),
                           keys_heard);
}

}  // namespace kcds::game_client
