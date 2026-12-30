#include "../chords.hpp"

#include <cstdio>
#include <set>

namespace {

int failures = 0;

void expect(bool condition, const char* what) {
  if (!condition) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  using namespace kcds::runtime::keybinds;
  std::set<std::string> keys;
  const auto down = [&](const std::string& name) { return keys.count(name) != 0; };
  const std::vector<std::string> bound = {"home", "ctrl+home", "ctrl+shift+home", "alt+f6"};
  ChordPresses presses;
  const auto hold = [&](std::set<std::string> now) {
    keys = std::move(now);
    presses.step(bound, down);
  };

  expect(key_of("ctrl+shift+home") == "home" && key_of("np_add") == "np_add", "key of an input");
  expect(is_modifier_key("rctrl") && !is_modifier_key("home"), "modifier keys");
  keys = {"rshift", "lctrl"};
  expect(held_modifiers(down) == "ctrl+shift+", "modifiers in their order, either side");

  hold({"home"});
  expect(presses.pressed("home") && !presses.pressed("ctrl+home"), "the key alone");
  hold({"home", "lctrl"});
  expect(presses.pressed("home"), "a modifier pressed later changes nothing");
  hold({});
  expect(!presses.pressed("home"), "released");

  hold({"rctrl"});
  hold({"rctrl", "home"});
  expect(presses.pressed("ctrl+home") && !presses.pressed("home"), "the combination only");
  hold({"home"});
  expect(presses.pressed("ctrl+home") && !presses.pressed("home"), "held until the key goes up");

  hold({});
  hold({"lctrl", "lshift", "home"});
  expect(presses.pressed("ctrl+shift+home") && !presses.pressed("ctrl+home"), "most modifiers");
  hold({});
  hold({"lshift", "home"});
  expect(presses.pressed("home"), "an unbound modifier leaves the key alone");

  hold({"f6"});
  expect(!presses.pressed("alt+f6"), "a combination needs its modifier");
  hold({"f6", "lalt"});
  expect(!presses.pressed("alt+f6"), "held before the key");
  hold({"lalt"});
  hold({"lalt", "f6"});
  expect(presses.pressed("alt+f6"), "pressed again with it");

  // Malformed, unknown, duplicate, left/right-prefixed and controller combinations never press.
  const std::vector<std::string> bad_bound = {"foo+pgdn", "lctrl+home", "ctrl+xi_a", "+++",
                                              "ctrl+ctrl+home"};
  ChordPresses bad_presses;
  keys = {"lctrl", "pgdn", "home", "xi_a"};
  bad_presses.step(bad_bound, down);
  for (const std::string& input : bad_bound) {
    expect(!bad_presses.pressed(input), ("rejected " + input).c_str());
  }

  if (failures == 0) {
    std::printf("ok\n");
  }
  return failures == 0 ? 0 : 1;
}
