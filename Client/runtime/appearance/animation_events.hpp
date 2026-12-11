// The player woman's animation events: one file of both clip sets' events, and the hand cues a
// male clip borrows from its female twin.
//
// A skeleton reads the events (a clip's spawnitem, its sounds, its footsteps) of one file, its
// $AnimEventDatabase. The player woman plays the male clips, and after them the fragments only the
// game's women have (female_skeleton.hpp), so her file is the male events with the female clips'
// entries after them.
//
// Where both sets have a clip of the same file name (farmer_get_water.caf), she plays the male
// one, and the hand's cues may be the female twin's only: the woman's clip takes the wineskin out
// (spawnitem) and puts it away (despawnitem), the man's has neither. The game keeps a male clip's
// events from the male file whatever her file says, so the cues are not written into it:
// lent_cues() lists them, and a prop that follows the animation (animation_props.hpp) plays them
// at their times in the clip. A file name that more than one female clip has lends nothing: which
// twin it means is not known.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace kcds::runtime::appearance::animation_events {

// The male events with the female clips' entries after them; "" when either is not an event list.
std::string merged(const std::string& male, const std::string& female);

// A hand cue a clip borrows: the event (spawnitem, despawnitem, pickup, place, attach...), its
// parameter as the event list writes it, and its time in the clip, 0 at its start to 1 at its end.
struct LentCue {
  float time = 0.0f;
  std::string event;
  std::string parameter;
};

// A clip's path as a key: lower case, '/' between folders, without the extension.
std::string clip_key(const std::string& path);

// The male clips without any hand cue whose file name one female clip has, each with that female
// clip's hand cues in their order, by the male clip's key.
std::map<std::string, std::vector<LentCue>> lent_cues(const std::string& male,
                                                      const std::string& female);

}  // namespace kcds::runtime::appearance::animation_events
