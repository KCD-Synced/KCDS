// The player woman's animation events: one file of both clip sets' events.
//
// A skeleton reads the events (a clip's spawnitem, its sounds, its footsteps) of one file, its
// $AnimEventDatabase. The player woman plays the male clips, and after them the fragments only the
// game's women have (female_skeleton.hpp), so her file is the male events with the female clips'
// entries after them.
//
// Where both sets have a clip of the same file name (farmer_get_water.caf), she plays the male
// one, and the hand's cues may be the female twin's only: the woman's clip takes the wineskin out
// (spawnitem) and puts it away (despawnitem), the man's has neither. Such a male entry without any
// hand cue gets the female twin's, at their times in the clip, so what her animation takes in hand
// comes for her as it does for the game's women. A file name that more than one female clip has is
// left alone: which twin it means is not known.
#pragma once

#include <string>

namespace kcds::runtime::appearance::animation_events {

// The male events with the female clips' entries after them, the male entries without a hand cue
// given those of their female twin; "" when either is not an event list.
std::string merged(const std::string& male, const std::string& female);

}  // namespace kcds::runtime::appearance::animation_events
