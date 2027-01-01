// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "mouse_turn.hpp"

#include <algorithm>
#include <cstddef>

namespace kcds::runtime::camera {
namespace {

// The player's mouse sensitivity, a middle one for when the console cannot be asked, and the least
// the game counts with.
constexpr const char* kSensitivity = "cl_sensitivity";
constexpr float kUsualSensitivity = 45.0f;
constexpr float kLeastSensitivity = 0.01f;
// The degrees a unit turns the player by at a sensitivity of 1, as the game's player input has it.
constexpr double kDegreesPerUnit = 0.00333;
// IConsole::GetCVar and ICVar::GetFVal.
constexpr std::size_t kConsoleGetCVar = 23;
constexpr std::size_t kCVarGetFloat = 4;
using GetCVar = void*(__fastcall*)(void* console, const char* name);
using CVarGetFloat = float(__fastcall*)(void* cvar);

template <class Fn>
Fn slot(void* object, std::size_t index) {
  return reinterpret_cast<Fn>((*static_cast<void***>(object))[index]);
}

float sensitivity() {
  void* console = game_client::console_slot ? *game_client::console_slot : nullptr;
  void* cvar = console ? slot<GetCVar>(console, kConsoleGetCVar)(console, kSensitivity) : nullptr;
  return cvar ? slot<CVarGetFloat>(cvar, kCVarGetFloat)(cvar) : kUsualSensitivity;
}

}  // namespace

double degrees_per_mouse_unit() {
  return kDegreesPerUnit * double((std::max)(sensitivity(), kLeastSensitivity));
}

}  // namespace kcds::runtime::camera
