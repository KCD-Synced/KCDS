#include "held_map_keys.hpp"

#include <map>
#include <string>

#include "kcd2s/testkit.hpp"

namespace {
using kcds::runtime::action_hints::HeldMapKeys;

std::map<std::string, bool> keys(bool x, bool e) {
  return {{"companion_interaction", x}, {"primary_action", e}};
}
}  // namespace

KCD2S_TEST(held_map_keys, nothing_while_the_map_is_on) {
  HeldMapKeys keys_held;
  KCD2S_CHECK(keys_held.poll(false, keys(true, false)).empty());
  KCD2S_CHECK(keys_held.poll(false, keys(false, false)).empty());
  KCD2S_CHECK(!keys_held.active());
}

KCD2S_TEST(held_map_keys, a_press_and_release_while_the_map_is_off) {
  HeldMapKeys keys_held;
  KCD2S_CHECK(keys_held.poll(true, keys(false, false)).empty());
  auto edges = keys_held.poll(true, keys(true, false));
  KCD2S_CHECK(edges.size() == 1);
  KCD2S_CHECK(edges[0].key == "companion_interaction");
  KCD2S_CHECK(edges[0].down);
  KCD2S_CHECK(keys_held.poll(true, keys(true, false)).empty());
  edges = keys_held.poll(true, keys(false, false));
  KCD2S_CHECK(edges.size() == 1);
  KCD2S_CHECK(!edges[0].down);
}

KCD2S_TEST(held_map_keys, a_key_down_when_the_map_went_off_is_no_press) {
  HeldMapKeys keys_held;
  KCD2S_CHECK(keys_held.poll(true, keys(true, false)).empty());
  // Its release is one: the hints see the press the game gave them end.
  const auto edges = keys_held.poll(true, keys(false, false));
  KCD2S_CHECK(edges.size() == 1);
  KCD2S_CHECK(!edges[0].down);
}

KCD2S_TEST(held_map_keys, keys_down_when_the_map_comes_back_are_forgotten) {
  HeldMapKeys keys_held;
  keys_held.poll(true, keys(false, false));
  keys_held.poll(true, keys(true, true));
  KCD2S_CHECK(keys_held.poll(false, keys(true, true)).empty());
  KCD2S_CHECK(keys_held.forgotten().size() == 2);
  KCD2S_CHECK(!keys_held.active());
  // Only on the frame it came back.
  keys_held.poll(false, keys(true, true));
  KCD2S_CHECK(keys_held.forgotten().empty());
  // Off again: the keys held through are no new press.
  KCD2S_CHECK(keys_held.poll(true, keys(true, true)).empty());
}

KCD2S_TEST(held_map_keys, a_key_first_seen_is_no_press) {
  HeldMapKeys keys_held;
  keys_held.poll(true, {{"primary_action", false}});
  KCD2S_CHECK(keys_held.poll(true, keys(true, false)).empty());
  const auto edges = keys_held.poll(true, keys(false, false));
  KCD2S_CHECK(edges.size() == 1);
  KCD2S_CHECK(edges[0].key == "companion_interaction");
}
