#include "animation_events.hpp"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace kcds::runtime::appearance::animation_events {
namespace {

constexpr char kListEnd[] = "</anim_event_list>";
constexpr char kAnimation[] = "<animation name=\"";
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

// The value of an event line's attribute (` time="`, with the space, so endTime is not it).
std::string attribute(const std::string& line, const char* name) {
  const std::string key = std::string(" ") + name + "=\"";
  const std::size_t from = line.find(key);
  if (from == kNone) {
    return {};
  }
  const std::size_t value = from + key.size();
  const std::size_t end = line.find('"', value);
  return end == kNone ? std::string() : line.substr(value, end - value);
}

// An entry's hand cues, in their order.
std::vector<LentCue> hand_cues(const std::string& text, const Entry& entry) {
  std::vector<LentCue> cues;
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
    if (name_end == kNone) {
      continue;
    }
    LentCue cue;
    cue.event = lower(line.substr(name_from, name_end - name_from));
    if (!is_hand_cue(cue.event)) {
      continue;
    }
    cue.time = std::strtof(attribute(line, "time").c_str(), nullptr);
    cue.parameter = attribute(line, "parameter");
    cues.push_back(cue);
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
  // The female clips' entries: their names are their own paths, so no clip gets its events twice.
  std::string events = male.substr(0, male_end);
  for (const Entry& entry : entries_of(female, female_end)) {
    if (entry.name.rfind(kFemaleClipPrefix, 0) == 0) {
      events.append(female, entry.from, entry.to - entry.from);
    }
  }
  events += kListEnd;
  return events;
}

std::string clip_key(const std::string& path) {
  std::string key = lower(path);
  for (char& c : key) {
    if (c == '\\') {
      c = '/';
    }
  }
  const std::size_t slash = key.rfind('/');
  const std::size_t dot = key.rfind('.');
  if (dot != kNone && (slash == kNone || dot > slash)) {
    key.resize(dot);
  }
  return key;
}

std::map<std::string, std::vector<LentCue>> lent_cues(const std::string& male,
                                                      const std::string& female) {
  std::map<std::string, std::vector<LentCue>> lent;
  const std::size_t male_end = male.rfind(kListEnd);
  const std::size_t female_end = female.rfind(kListEnd);
  if (male_end == kNone || female_end == kNone) {
    return lent;
  }
  // The hand cues of each female clip's file name; none for a name two clips share.
  std::map<std::string, std::vector<LentCue>> twins;
  for (const Entry& entry : entries_of(female, female_end)) {
    if (entry.name.rfind(kFemaleClipPrefix, 0) != 0) {
      continue;
    }
    const auto [twin, fresh] = twins.emplace(file_name(entry.name), hand_cues(female, entry));
    if (!fresh) {
      twin->second.clear();
    }
  }
  for (const Entry& entry : entries_of(male, male_end)) {
    const auto twin = twins.find(file_name(entry.name));
    if (twin != twins.end() && !twin->second.empty() && hand_cues(male, entry).empty()) {
      lent[clip_key(entry.name)] = twin->second;
    }
  }
  return lent;
}

}  // namespace kcds::runtime::appearance::animation_events
