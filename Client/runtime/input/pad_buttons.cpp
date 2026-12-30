#include "pad_buttons.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xinput.h>

#include <atomic>

#include "../keybinds/input_names.hpp"

namespace kcds::runtime::input {
namespace {

using GetPadState = DWORD(WINAPI*)(DWORD user, XINPUT_STATE* state);

constexpr BYTE kTriggerDown = XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
constexpr ULONGLONG kEmptySlotMs = 2000;

// When a slot found empty is asked again (GetTickCount64).
std::atomic<ULONGLONG> ask_again[XUSER_MAX_COUNT];

}  // namespace

unsigned pad_buttons() {
  static const GetPadState get_state = [] {
    HMODULE xinput = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!xinput) {
      xinput = LoadLibraryExW(L"xinput9_1_0.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }
    return xinput ? reinterpret_cast<GetPadState>(GetProcAddress(xinput, "XInputGetState"))
                  : nullptr;
  }();
  if (!get_state) {
    return 0;
  }
  const ULONGLONG now = GetTickCount64();
  unsigned buttons = 0;
  for (DWORD user = 0; user < XUSER_MAX_COUNT; ++user) {
    if (now < ask_again[user].load()) {
      continue;
    }
    XINPUT_STATE state{};
    if (get_state(user, &state) != ERROR_SUCCESS) {
      ask_again[user].store(now + kEmptySlotMs);
      continue;
    }
    buttons |= state.Gamepad.wButtons;
    if (state.Gamepad.bLeftTrigger > kTriggerDown) {
      buttons |= keybinds::kPadLeftTrigger;
    }
    if (state.Gamepad.bRightTrigger > kTriggerDown) {
      buttons |= keybinds::kPadRightTrigger;
    }
  }
  return buttons;
}

}  // namespace kcds::runtime::input
