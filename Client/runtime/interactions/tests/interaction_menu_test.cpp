#include "../interaction_menu.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace {
namespace menu = kcds::runtime::interactions::menu;
using menu::Candidate;
using menu::Slot;

constexpr std::uint8_t kUse = 0;     // primary_action
constexpr std::uint8_t kScript = 6;  // script_action

std::vector<std::uint32_t> ids(std::initializer_list<std::uint32_t> list) {
  return std::vector<std::uint32_t>(list);
}
}  // namespace

KCD2S_TEST(interaction_menu, one_interaction_is_a_plain_hint) {
  const auto slots = menu::arrange({{7, kUse, false, true}}, 4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{1});
  KCD2S_CHECK(slots[0] == (Slot{kUse, false, ids({7})}));
}

KCD2S_TEST(interaction_menu, keys_of_one_target_stay_their_own_hints) {
  const auto slots = menu::arrange({{1, kUse, false, true}, {2, kScript, false, true}}, 4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{2});
  KCD2S_CHECK(slots[0] == (Slot{kUse, false, ids({1})}));
  KCD2S_CHECK(slots[1] == (Slot{kScript, false, ids({2})}));
}

KCD2S_TEST(interaction_menu, press_interactions_on_one_key_make_a_choice) {
  // The cart's load hint is the target; two at a position beside it on the same key join it.
  const auto slots = menu::arrange(
      {{10, kScript, false, true}, {11, kScript, false, false}, {12, kScript, false, false}}, 4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{1});
  KCD2S_CHECK(slots[0] == (Slot{kScript, false, ids({10, 11, 12})}));
}

KCD2S_TEST(interaction_menu, another_target_brings_no_key_of_its_own) {
  const auto slots = menu::arrange({{1, kUse, false, true}, {2, kScript, false, false}}, 4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{1});
  KCD2S_CHECK(slots[0] == (Slot{kUse, false, ids({1})}));
}

KCD2S_TEST(interaction_menu, hold_interactions_are_never_a_choice) {
  const auto slots = menu::arrange({{1, kUse, true, true},
                                    {2, kUse, true, true},
                                    {3, kUse, false, true},
                                    {4, kUse, true, false},
                                    {5, kUse, false, false}},
                                   4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{2});
  // The first hold interaction keeps the hold hint; the press ones beside it make a choice.
  KCD2S_CHECK(slots[0] == (Slot{kUse, true, ids({1})}));
  KCD2S_CHECK(slots[1] == (Slot{kUse, false, ids({3, 5})}));
}

KCD2S_TEST(interaction_menu, a_choice_holds_at_most_six) {
  std::vector<Candidate> candidates;
  for (std::uint32_t id = 1; id <= 8; ++id) {
    candidates.push_back({id, kScript, false, id <= 2});
  }
  const auto slots = menu::arrange(candidates, 4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{1});
  KCD2S_CHECK(slots[0] == (Slot{kScript, false, ids({1, 2, 3, 4, 5, 6})}));
}

KCD2S_TEST(interaction_menu, slots_stop_at_the_most) {
  const auto slots = menu::arrange({{1, 0, false, true},
                                    {2, 1, false, true},
                                    {3, 2, false, true},
                                    {4, 3, false, true},
                                    {5, 4, false, true}},
                                   4);
  KCD2S_CHECK_EQ(slots.size(), std::size_t{4});
  KCD2S_CHECK_EQ(slots[3].ids.front(), std::uint32_t{4});
}

KCD2S_TEST(interaction_menu, the_mark_follows_its_interaction) {
  KCD2S_CHECK_EQ(menu::keep_mark(ids({1, 2, 3}), 1, ids({1, 3, 2})), std::size_t{2});
  KCD2S_CHECK_EQ(menu::keep_mark(ids({1, 2, 3}), 1, ids({1, 3})), std::size_t{0});
  KCD2S_CHECK_EQ(menu::keep_mark({}, 0, ids({4, 5})), std::size_t{0});
}

KCD2S_TEST(interaction_menu, the_wheel_turns_round_the_ends) {
  // Towards the player (negative) marks the next entry, away the one before.
  KCD2S_CHECK_EQ(menu::turn(0, 3, -1), std::size_t{1});
  KCD2S_CHECK_EQ(menu::turn(2, 3, -1), std::size_t{0});
  KCD2S_CHECK_EQ(menu::turn(0, 3, 1), std::size_t{2});
  KCD2S_CHECK_EQ(menu::turn(1, 3, 7), std::size_t{0});
  KCD2S_CHECK_EQ(menu::turn(0, 0, 1), std::size_t{0});
}

KCD2S_TEST(interaction_menu, the_line_marks_the_chosen_entry) {
  KCD2S_CHECK_EQ(menu::line({"Load"}, 0), std::string("Load"));
  KCD2S_CHECK_EQ(menu::line({"Load", "Unload", "Lock"}, 1),
                 std::string("Load \xC2\xB7 [Unload] \xC2\xB7 Lock"));
  const std::string long_text(250, 'x');
  KCD2S_CHECK_EQ(menu::line({long_text, "Unload"}, 1), std::string("Unload (2/2)"));
  KCD2S_CHECK_EQ(menu::line({}, 0), std::string());
}
