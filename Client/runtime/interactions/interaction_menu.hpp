// How the world interactions the player aims at become hints (world_interactions.cpp): one hint
// per key and mode, and the press interactions that meet on one key a choice on that hint, as the
// client's ActionMenu shows it: "Load · [Unload] · Lock", the mouse wheel moving the mark and the
// key's press using the marked one. Pure logic, so it can be tested without the game.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kcds::runtime::interactions::menu {

// A choice holds at most this many interactions (the ActionMenu's most); more on one key are left
// out, the last in the order below.
constexpr std::size_t kMostEntries = 6;
// A choice's line is at most this long in bytes (the ActionMenu's most); a longer one shows only
// the marked entry and its place, "Unload (2/3)".
constexpr std::size_t kMostLineBytes = 256;

// An interaction the player aims at.
struct Candidate {
  std::uint32_t id = 0;
  std::uint8_t key = 0;
  bool hold = false;
  // On the target whose hints show (the nearest one aimed at): its hints come first and it alone
  // brings keys of its own. One on another target joins only a press hint on a key it brings.
  bool on_target = false;
};

// One hint: its key and mode and the interactions on it, two or more making a choice (press only).
struct Slot {
  std::uint8_t key = 0;
  bool hold = false;
  std::vector<std::uint32_t> ids;

  bool operator==(const Slot&) const = default;
};

// The hints for these candidates, given in their order (the target's first one first, then the
// order the interactions were added): one slot per key and mode of the target's, in the order its
// interactions come, at most most_slots. A hold slot keeps its first interaction only (a hold
// ring is one interaction's); a press slot takes every press interaction on its key, the target's
// first, up to kMostEntries.
inline std::vector<Slot> arrange(const std::vector<Candidate>& candidates, std::size_t most_slots) {
  std::vector<Slot> slots;
  auto find = [&slots](std::uint8_t key, bool hold) -> Slot* {
    for (Slot& slot : slots) {
      if (slot.key == key && slot.hold == hold) {
        return &slot;
      }
    }
    return nullptr;
  };
  auto join = [](Slot& slot, const Candidate& candidate) {
    if (slot.hold || slot.ids.size() >= kMostEntries) {
      return;
    }
    for (const std::uint32_t id : slot.ids) {
      if (id == candidate.id) {
        return;
      }
    }
    slot.ids.push_back(candidate.id);
  };
  for (const Candidate& candidate : candidates) {
    if (!candidate.on_target) {
      continue;
    }
    Slot* slot = find(candidate.key, candidate.hold);
    if (slot) {
      join(*slot, candidate);
      continue;
    }
    if (slots.size() < most_slots) {
      slots.push_back(Slot{candidate.key, candidate.hold, {candidate.id}});
    }
  }
  for (const Candidate& candidate : candidates) {
    if (candidate.on_target || candidate.hold) {
      continue;
    }
    Slot* slot = find(candidate.key, false);
    if (slot) {
      join(*slot, candidate);
    }
  }
  return slots;
}

// The mark after the choice's entries changed: on the interaction marked before while it is still
// there, else on the first.
inline std::size_t keep_mark(const std::vector<std::uint32_t>& before, std::size_t marked,
                             const std::vector<std::uint32_t>& now) {
  if (marked < before.size()) {
    for (std::size_t index = 0; index < now.size(); ++index) {
      if (now[index] == before[marked]) {
        return index;
      }
    }
  }
  return 0;
}

// The mark after the wheel turned this many whole notches (away from the player positive: the
// entry before), round the ends, as the ActionMenu's.
inline std::size_t turn(std::size_t marked, std::size_t count, int notches) {
  if (count == 0) {
    return 0;
  }
  const long long n = static_cast<long long>(count);
  const long long moved = (static_cast<long long>(marked) - notches) % n;
  return static_cast<std::size_t>((moved + n) % n);
}

// The hint's text: one entry's own text; a choice's every entry with the marked one in brackets,
// joined as the ActionMenu joins them, or only the marked entry and its place when that is longer
// than kMostLineBytes.
inline std::string line(const std::vector<std::string>& texts, std::size_t marked) {
  if (texts.empty()) {
    return {};
  }
  if (marked >= texts.size()) {
    marked = 0;
  }
  if (texts.size() == 1) {
    return texts.front();
  }
  std::string full;
  for (std::size_t index = 0; index < texts.size(); ++index) {
    if (index > 0) {
      full += " \xC2\xB7 ";
    }
    if (index == marked) {
      full += "[" + texts[index] + "]";
    } else {
      full += texts[index];
    }
  }
  if (full.size() <= kMostLineBytes) {
    return full;
  }
  return texts[marked] + " (" + std::to_string(marked + 1) + "/" + std::to_string(texts.size()) +
         ")";
}

}  // namespace kcds::runtime::interactions::menu
