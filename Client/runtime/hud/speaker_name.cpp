// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "speaker_name.hpp"

#include <atomic>
#include <cstddef>

#include "../core/log.hpp"

namespace kcds::runtime::hud::speaker_name {
namespace {

constexpr const char* kSpeakerName = "wh_ui_EnableSubtitleSpeakerName";
constexpr std::size_t kConsoleGetCVar = 23;
constexpr std::size_t kCVarGetInt = 2;
constexpr std::size_t kCVarSetInt = 7;
using GetCVar = void*(__fastcall*)(void* console, const char* name);
using CVarGetInt = int(__fastcall*)(void* cvar);
using CVarSetInt = void(__fastcall*)(void* cvar, int value);

template <class Fn>
Fn slot(void* object, std::size_t index) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[index]);
}

std::atomic<bool> wanted{false};
// Whether the variable is held off now, and the player's own value to give back.
bool holding = false;
int player_value = 1;

void* variable() {
  void* console = game_client::console_slot ? *game_client::console_slot : nullptr;
  return console ? slot<GetCVar>(console, kConsoleGetCVar)(console, kSpeakerName) : nullptr;
}

}  // namespace

void set_held(bool held) {
  wanted.store(held);
}

void frame(bool in_world) {
  const bool hold = in_world && wanted.load();
  if (!hold && !holding) {
    return;
  }
  void* cvar = variable();
  if (!cvar) {
    return;
  }
  const int value = slot<CVarGetInt>(cvar, kCVarGetInt)(cvar);
  if (hold) {
    // The player's value when the hold starts, or what they chose in the settings meanwhile.
    if (!holding || value != 0) {
      player_value = value;
    }
    if (value != 0) {
      slot<CVarSetInt>(cvar, kCVarSetInt)(cvar, 0);
    }
    if (!holding) {
      game_client::log("HUD speaker name held off (the player's setting %d)", player_value);
    }
    holding = true;
    return;
  }
  holding = false;
  if (value != player_value) {
    slot<CVarSetInt>(cvar, kCVarSetInt)(cvar, player_value);
  }
  game_client::log("HUD speaker name given back (%d)", player_value);
}

}  // namespace kcds::runtime::hud::speaker_name
