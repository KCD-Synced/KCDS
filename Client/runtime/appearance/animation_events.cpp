#include "animation_events.hpp"

#include <cstddef>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace kcds::runtime::appearance::animation_events {
namespace {

constexpr char kListEnd[] = "</anim_event_list>";
constexpr char kAnimation[] = "<animation name=\"";
constexpr char kAnimationEnd[] = "</animation>";
constexpr char kEvent[] = "<event name=\"";
constexpr char kFemaleClipPrefix[] = "animations/humans/female/";
// The events by which a clip's hand takes an item or lets it go (the props that follow an
// animation go by them).
constexpr const char* kHandCues[] = {"spawnitem", "despawnitem", "pickup",     "place",
                                     "attach",    "attachright", "attachleft", "attachobject",
                                     "detach",    "detachobject"};
constexpr std::size_t kNone = std::string::npos;

std::string lower(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') {
      c = char(c - 'A' + 'a');
    }
  }
  return text;
}

// One clip's entry of an event list: from the start of its line to the start of the next entry's
// line, and its clip's path in lower case.
struct Entry {
  std::size_t from = 0;
  std::size_t to = 0;
  std::string name;
};

// The entries of an event list before `end` (its closing tag), one after the other.
std::vector<Entry> entries_of(const std::string& text, std::size_t end) {
  std::vector<Entry> found;
  std::size_t at = text.find(kAnimation);
  while (at != kNone && at < end) {
    std::size_t next = text.find(kAnimation, at + 1);
    if (next == kNone || next > end) {
      next = end;
    }
    const std::size_t line = text.rfind('\n', at);
    const std::size_t next_line = text.rfind('\n', next);
    Entry entry;
    entry.from = line == kNone ? at : line + 1;
    entry.to = next_line == kNone || next_line < at ? next : next_line + 1;
    const std::size_t name_from = at + std::strlen(kAnimation);
    const std::size_t name_end = text.find('"', name_from);
    if (name_end != kNone && name_end < entry.to) {
      entry.name = lower(text.substr(name_from, name_end - name_from));
    }
    found.push_back(entry);
    at = next == end ? kNone : next;
  }
  return found;
}

// A clip's file name, its path's last part.
std::string file_name(const std::string& path) {
  const std::size_t slash = path.rfind('/');
  return slash == kNone ? path : path.substr(slash + 1);
}

bool is_hand_cue(const std::string& event) {
  for (const char* cue : kHandCues) {
    if (event == cue) {
      return true;
    }
  }
  return false;
}

// The lines of an entry's hand cues, as they stand.
std::string hand_cues(const std::string& text, const Entry& entry) {
  std::string cues;
  std::size_t at = entry.from;
  while (at < entry.to) {
    const std::size_t end = text.find('\n', at);
    const std::size_t stop = end == kNone || end + 1 > entry.to ? entry.to : end + 1;
    const std::string line = text.substr(at, stop - at);
    at = stop;
    const std::size_t event = line.find(kEvent);
    if (event == kNone) {
      continue;
    }
    const std::size_t name_from = event + std::strlen(kEvent);
    const std::size_t name_end = line.find('"', name_from);
    if (name_end == kNone || !is_hand_cue(lower(line.substr(name_from, name_end - name_from)))) {
      continue;
    }
    cues += line;
    if (cues.back() != '\n') {
      cues += '\n';
    }
  }
  return cues;
}

}  // namespace

std::string merged(const std::string& male, const std::string& female) {
  const std::size_t male_end = male.rfind(kListEnd);
  const std::size_t female_end = female.rfind(kListEnd);
  if (male_end == kNone || female_end == kNone) {
    return {};
  }
  // The female clips' entries (their names are their own paths, so no clip gets its events
  // twice), and the hand cues of each female clip's file name ("" for a name two clips share).
  std::string female_entries;
  std::map<std::string, std::string> twins;
  for (const Entry& entry : entries_of(female, female_end)) {
    if (entry.name.rfind(kFemaleClipPrefix, 0) != 0) {
      continue;
    }
    female_entries.append(female, entry.from, entry.to - entry.from);
    const auto [twin, fresh] = twins.emplace(file_name(entry.name), hand_cues(female, entry));
    if (!fresh) {
      twin->second.clear();
    }
  }
  // The male entries, those without a hand cue given their female twin's before their end.
  std::string events;
  std::size_t copied = 0;
  for (const Entry& entry : entries_of(male, male_end)) {
    const auto twin = twins.find(file_name(entry.name));
    if (twin == twins.end() || twin->second.empty() || !hand_cues(male, entry).empty()) {
      continue;
    }
    const std::size_t close = male.rfind(kAnimationEnd, entry.to);
    if (close == kNone || close < entry.from) {
      continue;
    }
    const std::size_t line = male.rfind('\n', close);
    const std::size_t insert = line == kNone || line < entry.from ? close : line + 1;
    events.append(male, copied, insert - copied);
    events += twin->second;
    copied = insert;
  }
  events.append(male, copied, male_end - copied);
  events += female_entries;
  events += kListEnd;
  return events;
}

}  // namespace kcds::runtime::appearance::animation_events
