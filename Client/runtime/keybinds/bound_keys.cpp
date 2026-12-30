#include "bound_keys.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../chat/chat_overlay.hpp"
#include "../input/pad_buttons.hpp"
#include "../input/resource_input.hpp"
#include "../input/wheel_pulses.hpp"
#include "chords.hpp"
#include "input_names.hpp"
#include "keybinds.hpp"

namespace kcds::runtime::keybinds {
namespace {

// Engine thread only.
input::WheelPulses wheel;
ChordPresses presses;

bool key_held(unsigned virtual_key) {
  return virtual_key != 0 && (GetAsyncKeyState(static_cast<int>(virtual_key)) & 0x8000) != 0;
}

}  // namespace

void sample_wheel() {
  // An open ActionMenu takes the wheel.
  wheel.step(kcd2s::native_chat::wheel_total(), !input::wheel_wanted_by_runtime());
}

bool input_down(const std::string& name) {
  const Input input = input_named(name);
  switch (input.kind) {
    case InputKind::Scan:
      return key_held(MapVirtualKeyExW(input.code, MAPVK_VSC_TO_VK_EX, GetKeyboardLayout(0)));
    case InputKind::Virtual:
      return key_held(input.code);
    case InputKind::Pad:
      return (input::pad_buttons() & input.code) != 0;
    case InputKind::Wheel:
      return input.code == kWheelUp ? wheel.up() : wheel.down();
    case InputKind::None:
      break;
  }
  return false;
}

void sample_presses(const std::vector<std::string>& bound) {
  presses.step(bound, input_down);
}

bool held(const std::string& action) {
  for (const std::string& name : keys_of(action)) {
    if (presses.pressed(name)) {
      return true;
    }
  }
  return false;
}

}  // namespace kcds::runtime::keybinds
