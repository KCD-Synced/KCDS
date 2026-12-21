#include "tag_groups.hpp"
#include "kcd2s/testkit.hpp"

#include <array>
#include <vector>

using kcds::runtime::player_animation::displaced_tag;
using kcds::runtime::player_animation::group_empty;
using kcds::runtime::player_animation::GroupTagState;
using kcds::runtime::player_animation::kNoGroupTag;
using kcds::runtime::player_animation::tag_held;
using kcds::runtime::player_animation::TagLayout;

namespace {
// Byte 0: a hand group (mask 0x07) with fists (1), cup (2), torch (3) and sword (4); byte 1: a
// flag tag.
constexpr int kFists = 0;
constexpr int kCup = 1;
constexpr int kTorch = 2;
constexpr int kSword = 3;
constexpr int kFlag = 4;
constexpr std::array<std::uint8_t, 10> kValues = {0, 1, 0, 2, 0, 3, 0, 4, 1, 0x10};
constexpr std::array<std::uint8_t, 2> kMasks = {0, 0x07};

TagLayout layout() {
  TagLayout tags;
  tags.values = kValues.data();
  tags.tag_count = 5;
  tags.masks = kMasks.data();
  tags.group_count = 1;
  tags.state_bytes = 20;
  return tags;
}

// Applies a tag set or clear to `state` the way the game's context does.
void apply_tag(const TagLayout& tags, std::array<std::uint8_t, 20>& state, int tag, bool on) {
  const std::uint8_t byte = tags.values[2 * tag];
  const std::uint8_t value = tags.values[2 * tag + 1];
  const int group = kcds::runtime::player_animation::tag_group(tags, tag);
  if (group != kNoGroupTag) {
    const std::uint8_t mask = tags.masks[2 * group + 1];
    if (on) {
      state[byte] = static_cast<std::uint8_t>((state[byte] & ~mask) | value);
    } else if ((state[byte] & mask) == value) {
      state[byte] = static_cast<std::uint8_t>(state[byte] & ~mask);
    }
    return;
  }
  if (on) {
    state[byte] = static_cast<std::uint8_t>(state[byte] | value);
  } else {
    state[byte] = static_cast<std::uint8_t>(state[byte] & ~value);
  }
}

void clear_recorded_tags(const TagLayout& tags, std::array<std::uint8_t, 20>& state,
                         const std::vector<int>& set_tags, const GroupTagState& tracked) {
  for (const int id : set_tags) {
    if (!tracked.should_clear(tags, id)) {
      continue;
    }
    apply_tag(tags, state, id, false);
    const int restore = tracked.restore_after_clear(tags, state.data(), id);
    if (restore != kNoGroupTag) {
      apply_tag(tags, state, restore, true);
    }
  }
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

KCD2S_TEST(tag_groups, two_sequential_tags_in_the_same_group_restore_the_original_game_tag) {
  const TagLayout tags = layout();
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;  // the game holds fists before the request
  GroupTagState tracked;
  const std::vector<int> set_tags = {kCup, kTorch};

  // Setting cup first displaces fists; setting torch next must not replace fists with cup.
  KCD2S_CHECK(tracked.note_set(tags, state.data(), kCup) == kFists);
  apply_tag(tags, state, kCup, true);
  KCD2S_CHECK(tracked.note_set(tags, state.data(), kTorch) == kNoGroupTag);
  apply_tag(tags, state, kTorch, true);
  KCD2S_CHECK(tag_held(tags, state.data(), kTorch));

  clear_recorded_tags(tags, state, set_tags, tracked);
  KCD2S_CHECK(tag_held(tags, state.data(), kFists));
  KCD2S_CHECK(!tag_held(tags, state.data(), kCup));
  KCD2S_CHECK(!tag_held(tags, state.data(), kTorch));
}

KCD2S_TEST(tag_groups, two_sequential_tags_in_an_empty_group_leave_the_group_empty) {
  const TagLayout tags = layout();
  std::array<std::uint8_t, 20> state{};
  GroupTagState tracked;
  const std::vector<int> set_tags = {kCup, kTorch};

  KCD2S_CHECK(tracked.note_set(tags, state.data(), kCup) == kNoGroupTag);
  apply_tag(tags, state, kCup, true);
  KCD2S_CHECK(tracked.note_set(tags, state.data(), kTorch) == kNoGroupTag);
  apply_tag(tags, state, kTorch, true);

  clear_recorded_tags(tags, state, set_tags, tracked);
  KCD2S_CHECK(group_empty(tags, state.data(), kCup));
}

KCD2S_TEST(tag_groups, a_held_group_tag_replaced_later_in_the_same_request_still_comes_back) {
  const TagLayout tags = layout();
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;  // fists already held
  GroupTagState tracked;
  const std::vector<int> set_tags = {kFists, kCup};

  KCD2S_CHECK(tracked.note_set(tags, state.data(), kFists) == kNoGroupTag);
  apply_tag(tags, state, kFists, true);
  KCD2S_CHECK(tracked.note_set(tags, state.data(), kCup) == kNoGroupTag);
  apply_tag(tags, state, kCup, true);

  clear_recorded_tags(tags, state, set_tags, tracked);
  KCD2S_CHECK(tag_held(tags, state.data(), kFists));
}

KCD2S_TEST(tag_groups, a_group_taken_by_the_game_meanwhile_is_not_overwritten_on_clear) {
  const TagLayout tags = layout();
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;  // fists
  GroupTagState tracked;
  const std::vector<int> set_tags = {kCup, kTorch};

  KCD2S_CHECK(tracked.note_set(tags, state.data(), kCup) == kFists);
  apply_tag(tags, state, kCup, true);
  KCD2S_CHECK(tracked.note_set(tags, state.data(), kTorch) == kNoGroupTag);
  apply_tag(tags, state, kTorch, true);
  // The game equips a sword before the request ends.
  apply_tag(tags, state, kSword, true);

  clear_recorded_tags(tags, state, set_tags, tracked);
  KCD2S_CHECK(tag_held(tags, state.data(), kSword));
}

KCD2S_TEST(tag_groups, previously_held_tags_stay_on_when_cleared) {
  const TagLayout tags = layout();
  std::array<std::uint8_t, 20> state{};
  state[0] = 1;     // fists already held
  state[1] = 0x10;  // flag already held
  GroupTagState tracked;
  const std::vector<int> set_tags = {kFists, kFlag};

  KCD2S_CHECK(tracked.note_set(tags, state.data(), kFists) == kNoGroupTag);
  apply_tag(tags, state, kFists, true);
  KCD2S_CHECK(tracked.note_set(tags, state.data(), kFlag) == kNoGroupTag);
  apply_tag(tags, state, kFlag, true);

  clear_recorded_tags(tags, state, set_tags, tracked);
  KCD2S_CHECK(tag_held(tags, state.data(), kFists));
  KCD2S_CHECK(tag_held(tags, state.data(), kFlag));
}
