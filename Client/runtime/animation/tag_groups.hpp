#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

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

// The group index of `tag` in `layout`, or kNoGroupTag when `tag` belongs to no group or is out
// of range.
inline int tag_group(const TagLayout& layout, int tag) {
  if (!layout.values || !layout.masks || tag < 0 || tag >= layout.tag_count) {
    return kNoGroupTag;
  }
  const std::uint8_t byte = layout.values[2 * tag];
  const std::uint8_t value = layout.values[2 * tag + 1];
  if (byte >= layout.state_bytes || value == 0) {
    return kNoGroupTag;
  }
  for (std::int32_t group = 0; group < layout.group_count; ++group) {
    const std::uint8_t mask = layout.masks[2 * group + 1];
    if (layout.masks[2 * group] == byte && (value & mask) == value) {
      return group;
    }
  }
  return kNoGroupTag;
}

// The tag that setting `tag` puts out of its place: the other tag its group holds in `state`, or
// kNoGroupTag (a tag of no group, an empty group, or the tag itself).
inline int displaced_tag(const TagLayout& layout, const std::uint8_t* state, int tag) {
  if (!state) {
    return kNoGroupTag;
  }
  const int group = tag_group(layout, tag);
  if (group == kNoGroupTag) {
    return kNoGroupTag;
  }
  const std::uint8_t byte = layout.values[2 * tag];
  const std::uint8_t value = layout.values[2 * tag + 1];
  const std::uint8_t mask = layout.masks[2 * group + 1];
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
  const int group = tag_group(layout, tag);
  if (group != kNoGroupTag) {
    const std::uint8_t mask = layout.masks[2 * group + 1];
    return (state[byte] & mask) == value;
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
  const int group = tag_group(layout, tag);
  if (group != kNoGroupTag) {
    const std::uint8_t mask = layout.masks[2 * group + 1];
    return (state[byte] & mask) == 0;
  }
  return (state[byte] & value) == 0;
}

// Tracks the tags a request sets on a body's animation context so ending the request keeps tags
// the body already held and restores whatever tag each touched group originally held. When one
// request sets several tags from the same group in sequence, the group remembers the tag it held
// before the first one (or none if empty) rather than the request's own earlier tag.
class GroupTagState {
 public:
  // Called before setting `tag` on `state`. Returns the game tag newly displaced from `tag`'s
  // group on the first touch of that group, or kNoGroupTag otherwise.
  int note_set(const TagLayout& layout, const std::uint8_t* state, int tag) {
    const int group = tag_group(layout, tag);
    if (group == kNoGroupTag) {
      if (tag_held(layout, state, tag) &&
          std::find(held_flags_.begin(), held_flags_.end(), tag) == held_flags_.end()) {
        held_flags_.push_back(tag);
      }
      return kNoGroupTag;
    }
    for (auto& entry : groups_) {
      if (entry.group == group) {
        entry.last_tag = tag;
        return kNoGroupTag;
      }
    }
    const int displaced = displaced_tag(layout, state, tag);
    const int original =
        displaced != kNoGroupTag ? displaced : (tag_held(layout, state, tag) ? tag : kNoGroupTag);
    groups_.push_back({group, original, tag});
    return displaced;
  }

  // Whether `tag` should be cleared when the request ends: false for a tag the body already held
  // that still occupies its group (or a held flag), and false for an earlier group tag already
  // replaced by a later tag of the same group in this request.
  bool should_clear(const TagLayout& layout, int tag) const {
    const int group = tag_group(layout, tag);
    if (group == kNoGroupTag) {
      return std::find(held_flags_.begin(), held_flags_.end(), tag) == held_flags_.end();
    }
    for (const auto& entry : groups_) {
      if (entry.group == group) {
        return entry.last_tag == tag && entry.original_tag != tag;
      }
    }
    return true;
  }

  // Called after clearing `tag` from `state`. Returns the original tag to put back in `tag`'s
  // group if `tag` was the final tag this request set in that group and nothing else took the
  // group meanwhile, or kNoGroupTag otherwise.
  int restore_after_clear(const TagLayout& layout, const std::uint8_t* state, int tag) const {
    const int group = tag_group(layout, tag);
    if (group == kNoGroupTag) {
      return kNoGroupTag;
    }
    for (const auto& entry : groups_) {
      if (entry.group == group) {
        if (entry.last_tag == tag && entry.original_tag != kNoGroupTag &&
            entry.original_tag != tag && group_empty(layout, state, tag)) {
          return entry.original_tag;
        }
        return kNoGroupTag;
      }
    }
    return kNoGroupTag;
  }

  void clear() {
    groups_.clear();
    held_flags_.clear();
  }

 private:
  struct GroupEntry {
    int group = kNoGroupTag;
    int original_tag = kNoGroupTag;
    int last_tag = kNoGroupTag;
  };
  std::vector<GroupEntry> groups_;
  std::vector<int> held_flags_;
};

}  // namespace kcds::runtime::player_animation
