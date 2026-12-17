#pragma once

#include <cstddef>
#include <cstdint>

namespace kcds::runtime::player_animation {

// The tags of a body's animation context as the game keeps them: each tag is a value within one
// byte of the state, and a group (such as the hand's item) is a mask within one byte, so a group
// holds at most one of its tags. Setting a tag of a group puts it in place of the one the group
// held; clearing it leaves the group empty.
struct TagLayout {
  const std::uint8_t* values = nullptr;  // per tag: its byte, its value
  std::int32_t tag_count = 0;
  const std::uint8_t* masks = nullptr;  // per group: its byte, its mask
  std::int32_t group_count = 0;
  std::size_t state_bytes = 0;
};

inline constexpr int kNoGroupTag = -1;

// The tag that setting `tag` puts out of its place: the other tag its group holds in `state`, or
// kNoGroupTag (a tag of no group, an empty group, or the tag itself).
inline int displaced_tag(const TagLayout& layout, const std::uint8_t* state, int tag) {
  if (!layout.values || !layout.masks || !state || tag < 0 || tag >= layout.tag_count) {
    return kNoGroupTag;
  }
  const std::uint8_t byte = layout.values[2 * tag];
  const std::uint8_t value = layout.values[2 * tag + 1];
  if (byte >= layout.state_bytes || value == 0) {
    return kNoGroupTag;
  }
  for (std::int32_t group = 0; group < layout.group_count; ++group) {
    const std::uint8_t mask = layout.masks[2 * group + 1];
    if (layout.masks[2 * group] != byte || (value & mask) != value) {
      continue;
    }
    const std::uint8_t held = state[byte] & mask;
    if (held == 0 || held == value) {
      return kNoGroupTag;
    }
    for (std::int32_t other = 0; other < layout.tag_count; ++other) {
      if (layout.values[2 * other] == byte && layout.values[2 * other + 1] == held) {
        return other;
      }
    }
    return kNoGroupTag;
  }
  return kNoGroupTag;
}

// Whether `state` already holds `tag`: its group holds it, or, for a tag of no group, its bits are
// set.
inline bool tag_held(const TagLayout& layout, const std::uint8_t* state, int tag) {
  if (!layout.values || !layout.masks || !state || tag < 0 || tag >= layout.tag_count) {
    return false;
  }
  const std::uint8_t byte = layout.values[2 * tag];
  const std::uint8_t value = layout.values[2 * tag + 1];
  if (byte >= layout.state_bytes || value == 0) {
    return false;
  }
  for (std::int32_t group = 0; group < layout.group_count; ++group) {
    const std::uint8_t mask = layout.masks[2 * group + 1];
    if (layout.masks[2 * group] == byte && (value & mask) == value) {
      return (state[byte] & mask) == value;
    }
  }
  return (state[byte] & value) == value;
}

// Whether the group of `tag` holds no tag in `state` (also true for a tag of no group that is off).
inline bool group_empty(const TagLayout& layout, const std::uint8_t* state, int tag) {
  if (!layout.values || !layout.masks || !state || tag < 0 || tag >= layout.tag_count) {
    return false;
  }
  const std::uint8_t byte = layout.values[2 * tag];
  const std::uint8_t value = layout.values[2 * tag + 1];
  if (byte >= layout.state_bytes) {
    return false;
  }
  for (std::int32_t group = 0; group < layout.group_count; ++group) {
    const std::uint8_t mask = layout.masks[2 * group + 1];
    if (layout.masks[2 * group] == byte && (value & mask) == value) {
      return (state[byte] & mask) == 0;
    }
  }
  return (state[byte] & value) == 0;
}

}  // namespace kcds::runtime::player_animation
