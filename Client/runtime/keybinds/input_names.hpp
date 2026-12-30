// What the engine's input names stand for ("f6", "np_add", "mouse4", "mwheel_up", "xi_a"): every
// input the game's key binding screen can hand to a KCDS action, and how KCDS reads it.
//
// Keys the player's layout moves (letters, digits, punctuation) are read by their place on the
// keyboard (key_places.hpp), the other keys and the mouse buttons by their virtual key, controller
// buttons by their XInput bit, and the mouse wheel by the notches it turned. mouse6 to mouse8 have
// no virtual key: Windows reports five mouse buttons.
#pragma once

#include <cstdint>
#include <string>

#include "key_places.hpp"

namespace kcds::runtime::keybinds {

enum class InputKind { None, Scan, Virtual, Pad, Wheel };

struct Input {
  InputKind kind = InputKind::None;
  // Scan: a set 1 scan code. Virtual: a virtual key. Pad: an XInput button bit, or a trigger
  // below. Wheel: kWheelUp or kWheelDown.
  unsigned code = 0;
};

// The two triggers beside XInput's button bits.
inline constexpr unsigned kPadLeftTrigger = 0x10000;
inline constexpr unsigned kPadRightTrigger = 0x20000;

// Away from the player, and towards them.
inline constexpr unsigned kWheelUp = 1;
inline constexpr unsigned kWheelDown = 2;

struct NamedInput {
  const char* name;
  Input input;
};

inline constexpr NamedInput kNamedInputs[] = {
    {"mouse1", {InputKind::Virtual, 0x01}},
    {"mouse2", {InputKind::Virtual, 0x02}},
    {"mouse3", {InputKind::Virtual, 0x04}},
    {"mouse4", {InputKind::Virtual, 0x05}},
    {"mouse5", {InputKind::Virtual, 0x06}},
    {"mwheel_up", {InputKind::Wheel, kWheelUp}},
    {"mwheel_down", {InputKind::Wheel, kWheelDown}},
    {"backspace", {InputKind::Virtual, 0x08}},
    {"tab", {InputKind::Virtual, 0x09}},
    {"enter", {InputKind::Virtual, 0x0D}},
    {"pause", {InputKind::Virtual, 0x13}},
    {"capslock", {InputKind::Virtual, 0x14}},
    {"escape", {InputKind::Virtual, 0x1B}},
    {"space", {InputKind::Virtual, 0x20}},
    {"pgup", {InputKind::Virtual, 0x21}},
    {"pgdn", {InputKind::Virtual, 0x22}},
    {"end", {InputKind::Virtual, 0x23}},
    {"home", {InputKind::Virtual, 0x24}},
    {"left", {InputKind::Virtual, 0x25}},
    {"up", {InputKind::Virtual, 0x26}},
    {"right", {InputKind::Virtual, 0x27}},
    {"down", {InputKind::Virtual, 0x28}},
    {"print", {InputKind::Virtual, 0x2C}},
    {"insert", {InputKind::Virtual, 0x2D}},
    {"delete", {InputKind::Virtual, 0x2E}},
    {"np_0", {InputKind::Virtual, 0x60}},
    {"np_1", {InputKind::Virtual, 0x61}},
    {"np_2", {InputKind::Virtual, 0x62}},
    {"np_3", {InputKind::Virtual, 0x63}},
    {"np_4", {InputKind::Virtual, 0x64}},
    {"np_5", {InputKind::Virtual, 0x65}},
    {"np_6", {InputKind::Virtual, 0x66}},
    {"np_7", {InputKind::Virtual, 0x67}},
    {"np_8", {InputKind::Virtual, 0x68}},
    {"np_9", {InputKind::Virtual, 0x69}},
    {"np_multiply", {InputKind::Virtual, 0x6A}},
    {"np_add", {InputKind::Virtual, 0x6B}},
    {"np_subtract", {InputKind::Virtual, 0x6D}},
    {"np_period", {InputKind::Virtual, 0x6E}},
    {"np_divide", {InputKind::Virtual, 0x6F}},
    // Windows gives both Enter keys one virtual key.
    {"np_enter", {InputKind::Virtual, 0x0D}},
    {"numlock", {InputKind::Virtual, 0x90}},
    {"scrolllock", {InputKind::Virtual, 0x91}},
    {"lshift", {InputKind::Virtual, 0xA0}},
    {"rshift", {InputKind::Virtual, 0xA1}},
    {"lctrl", {InputKind::Virtual, 0xA2}},
    {"rctrl", {InputKind::Virtual, 0xA3}},
    {"lalt", {InputKind::Virtual, 0xA4}},
    {"ralt", {InputKind::Virtual, 0xA5}},
    {"xi_dpad_up", {InputKind::Pad, 0x0001}},
    {"xi_dpad_down", {InputKind::Pad, 0x0002}},
    {"xi_dpad_left", {InputKind::Pad, 0x0004}},
    {"xi_dpad_right", {InputKind::Pad, 0x0008}},
    {"xi_start", {InputKind::Pad, 0x0010}},
    {"xi_back", {InputKind::Pad, 0x0020}},
    {"xi_thumbl", {InputKind::Pad, 0x0040}},
    {"xi_thumbr", {InputKind::Pad, 0x0080}},
    {"xi_shoulderl", {InputKind::Pad, 0x0100}},
    {"xi_shoulderr", {InputKind::Pad, 0x0200}},
    {"xi_a", {InputKind::Pad, 0x1000}},
    {"xi_b", {InputKind::Pad, 0x2000}},
    {"xi_x", {InputKind::Pad, 0x4000}},
    {"xi_y", {InputKind::Pad, 0x8000}},
    {"xi_triggerl_btn", {InputKind::Pad, kPadLeftTrigger}},
    {"xi_triggerr_btn", {InputKind::Pad, kPadRightTrigger}},
};

// The number of a function key's name ("f1" to "f24"), 0 for any other name.
inline unsigned function_key_of(const std::string& name) {
  if (name.size() < 2 || name.size() > 3 || name[0] != 'f' || name[1] == '0') {
    return 0;
  }
  unsigned number = 0;
  for (std::size_t i = 1; i < name.size(); ++i) {
    if (name[i] < '0' || name[i] > '9') {
      return 0;
    }
    number = number * 10 + static_cast<unsigned>(name[i] - '0');
  }
  return number <= 24 ? number : 0;
}

// The input of an engine name; kind None for a name KCDS cannot read.
inline Input input_named(const std::string& name) {
  if (const std::uint16_t scan = places::scan_code_of(name)) {
    return {InputKind::Scan, scan};
  }
  if (const unsigned number = function_key_of(name)) {
    return {InputKind::Virtual, 0x6F + number};
  }
  for (const NamedInput& named : kNamedInputs) {
    if (name == named.name) {
      return named.input;
    }
  }
  return {};
}

// The name of the lowest controller button among these bits, null for none.
inline const char* pad_button_name(unsigned buttons) {
  for (const NamedInput& named : kNamedInputs) {
    if (named.input.kind == InputKind::Pad && (buttons & named.input.code) != 0) {
      return named.name;
    }
  }
  return nullptr;
}

}  // namespace kcds::runtime::keybinds
