// The speaker's name before the game's subtitles (its setting "Speaker name",
// wh_ui_EnableSubtitleSpeakerName), held off while a resource hides the HUD part SpeakerName.
//
// The game registers the variable without the cheat flag and applies it to its subtitles from the
// variable's change callback, so it is set as the console sets it (IConsole::GetCVar, slot 23;
// ICVar GetIVal slot 2, Set(int) slot 7). While held it is set back to 0 every frame: a player who
// turns it on in the game's settings sees it off again, and that choice is the one given back
// when the hold ends, the session ends or the player leaves the world.
//
// Engine thread.
#pragma once

namespace kcds::runtime::hud::speaker_name {

// Whether a resource holds the speaker's name off (any thread).
void set_held(bool held);

// Every frame on the engine thread.
void frame(bool in_world);

}  // namespace kcds::runtime::hud::speaker_name
