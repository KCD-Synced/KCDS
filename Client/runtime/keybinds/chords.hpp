// Key combinations: "ctrl+home" is Home pressed while a Ctrl key is held.
//
// A combination is written as its modifiers in the order ctrl, alt, shift and one input's engine
// name (input_names.hpp), joined with "+". Either Ctrl, Alt or Shift key counts. The modifiers
// matter when the key goes down: of the inputs bound to that key, the one with the most modifiers
// among those held takes the press and keeps it until the key goes up. So Ctrl+Home does not also
// press what is on Home, Home still works while the player runs with Shift, and letting go of Ctrl
// first presses nothing.
#pragma once

#include <cstddef>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "input_names.hpp"

namespace kcds::runtime::keybinds {

struct Modifier {
  const char* name;
  const char* left;
  const char* right;
};

inline constexpr Modifier kModifiers[] = {
    {"ctrl", "lctrl", "rctrl"},
    {"alt", "lalt", "ralt"},
    {"shift", "lshift", "rshift"},
};

inline bool is_modifier_key(const std::string& name) {
  for (const Modifier& modifier : kModifiers) {
    if (name == modifier.left || name == modifier.right) {
      return true;
    }
  }
  return false;
}

// The input of a combination without its modifiers; a plain input is its own.
inline std::string key_of(const std::string& input) {
  return input.substr(input.rfind('+') + 1);
}

// The modifiers held now as a combination writes them ("ctrl+shift+"), "" for none.
// down: whether the input of an engine name is held.
template <class Down>
std::string held_modifiers(const Down& down) {
  std::string held;
  for (const Modifier& modifier : kModifiers) {
    if (down(modifier.left) || down(modifier.right)) {
      held += std::string(modifier.name) + "+";
    }
  }
  return held;
}

// Which bound inputs are pressed, told every frame what is bound and what is down.
class ChordPresses {
 public:
  template <class Down>
  void step(const std::vector<std::string>& bound, const Down& down) {
    const std::string modifiers = held_modifiers(down);
    std::map<std::string, std::string> now;
    for (const std::string& input : bound) {
      const std::string key = key_of(input);
      if (input.find('+') != std::string::npos && input_named(key).kind == InputKind::Pad) {
        continue;
      }
      const auto before = pressed_.find(key);
      if (before != pressed_.end()) {
        if (now.count(key) == 0 && down(key)) {
          now[key] = before->second;
        }
        continue;
      }
      if (!down(key)) {
        continue;
      }
      // Empty when only combinations are bound to the key and none of them is held.
      std::string& taken = now[key];
      if (input.size() > taken.size() && modifiers_held(input, modifiers)) {
        taken = input;
      }
    }
    pressed_ = std::move(now);
  }

  bool pressed(const std::string& input) const {
    const auto found = pressed_.find(key_of(input));
    return found != pressed_.end() && found->second == input;
  }

 private:
  static bool has_token(const std::string& text, const std::string& token) {
    std::size_t start = 0;
    while (start < text.size()) {
      const std::size_t plus = text.find('+', start);
      const std::size_t end = plus == std::string::npos ? text.size() : plus;
      if (text.compare(start, end - start, token) == 0) {
        return true;
      }
      if (plus == std::string::npos) {
        break;
      }
      start = plus + 1;
    }
    return false;
  }

  static bool modifiers_held(const std::string& input, const std::string& held) {
    std::size_t start = 0;
    std::size_t seen = 0;
    while (true) {
      const std::size_t plus = input.find('+', start);
      if (plus == std::string::npos) {
        return start < input.size();
      }
      const std::string token = input.substr(start, plus - start);
      bool known = false;
      for (std::size_t i = 0; i < std::size(kModifiers); ++i) {
        if (token == kModifiers[i].name) {
          const std::size_t bit = std::size_t{1} << i;
          if ((seen & bit) != 0) {
            return false;
          }
          seen |= bit;
          known = true;
          break;
        }
      }
      if (!known || !has_token(held, token)) {
        return false;
      }
      start = plus + 1;
    }
  }

  // Each key held now, and the bound input that took its press.
  std::map<std::string, std::string> pressed_;
};

}  // namespace kcds::runtime::keybinds
