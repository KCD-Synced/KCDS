#include "tag_groups.hpp"
#include "kcd2s/testkit.hpp"

#include <array>

using kcds::runtime::player_animation::displaced_tag;
using kcds::runtime::player_animation::group_empty;
using kcds::runtime::player_animation::kNoGroupTag;
using kcds::runtime::player_animation::tag_held;
using kcds::runtime::player_animation::TagLayout;

namespace {
// Byte 0: a hand group (mask 0x07) with fists (1), cup (2) and torch (3); byte 1: a flag tag.
constexpr int kFists = 0;
constexpr int kCup = 1;
constexpr int kTorch = 2;
constexpr int kFlag = 3;
constexpr std::array<std::uint8_t, 8> kValues = {0, 1, 0, 2, 0, 3, 1, 0x10};
constexpr std::array<std::uint8_t, 2> kMasks = {0, 0x07};

TagLayout layout() {
  TagLayout tags;
  tags.values = kValues.data();
  tags.tag_count = 4;
  tags.masks = kMasks.data();
  tags.group_count = 1;
  tags.state_bytes = 20;
  return tags;
}
}  // namespace

KCD2S_TEST(tag_groups, a_group_tag_set_over_another_names_the_one_it_displaces) {
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;  // the fists
  KCD2S_CHECK(displaced_tag(layout(), state.data(), kCup) == kFists);
  KCD2S_CHECK(displaced_tag(layout(), state.data(), kTorch) == kFists);
}

KCD2S_TEST(tag_groups, nothing_is_displaced_from_an_empty_group_or_by_the_same_tag) {
  std::array<std::uint8_t, 20> state{};
  KCD2S_CHECK(displaced_tag(layout(), state.data(), kCup) == kNoGroupTag);
  state[0] = 2;  // the cup already
  KCD2S_CHECK(displaced_tag(layout(), state.data(), kCup) == kNoGroupTag);
}

KCD2S_TEST(tag_groups, a_flag_tag_displaces_nothing) {
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;
  state[1] = 0x20;
  KCD2S_CHECK(displaced_tag(layout(), state.data(), kFlag) == kNoGroupTag);
}

KCD2S_TEST(tag_groups, a_cleared_group_is_empty_until_another_tag_takes_it) {
  std::array<std::uint8_t, 20> state{};
  state[0] = 2;
  KCD2S_CHECK(!group_empty(layout(), state.data(), kCup));
  state[0] = 0;  // the cup cleared
  KCD2S_CHECK(group_empty(layout(), state.data(), kCup));
  state[0] = 3;  // the torch taken meanwhile: the fists do not come back over it
  KCD2S_CHECK(!group_empty(layout(), state.data(), kCup));
}

KCD2S_TEST(tag_groups, a_tag_is_held_only_while_its_group_or_its_bits_hold_it) {
  std::array<std::uint8_t, 20> state{};
  KCD2S_CHECK(!tag_held(layout(), state.data(), kFists));
  state[0] = 1;  // the fists
  KCD2S_CHECK(tag_held(layout(), state.data(), kFists));
  KCD2S_CHECK(!tag_held(layout(), state.data(), kCup));
  state[0] = 3;  // the torch: its value shares a bit with the fists, which it does not hold
  KCD2S_CHECK(!tag_held(layout(), state.data(), kFists));
  KCD2S_CHECK(tag_held(layout(), state.data(), kTorch));
  state[1] = 0x30;  // the flag among other bits
  KCD2S_CHECK(tag_held(layout(), state.data(), kFlag));
  state[1] = 0x20;
  KCD2S_CHECK(!tag_held(layout(), state.data(), kFlag));
}

KCD2S_TEST(tag_groups, a_layout_or_tag_out_of_range_is_left_alone) {
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;
  KCD2S_CHECK(displaced_tag(TagLayout{}, state.data(), kCup) == kNoGroupTag);
  KCD2S_CHECK(displaced_tag(layout(), state.data(), 9) == kNoGroupTag);
  KCD2S_CHECK(displaced_tag(layout(), state.data(), -1) == kNoGroupTag);
  KCD2S_CHECK(!group_empty(layout(), state.data(), 9));
  KCD2S_CHECK(!tag_held(TagLayout{}, state.data(), kFists));
  KCD2S_CHECK(!tag_held(layout(), state.data(), 9));
}
