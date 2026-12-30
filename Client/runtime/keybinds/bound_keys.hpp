// Whether a key bound to an action of the game client is held, and the KCDS group of the game's key
// binding settings those actions show in.
#pragma once

#include <string>

namespace kcds::runtime::keybinds {

// The group of the game client's own actions (voice chat, pointing) in the key binding settings.
// Like every name of ours it starts with kcds_: the screen orders such groups after the game's own
// and the game's texts look their labels up.
inline constexpr const char* kKcdsGroup = "kcds_main";
inline constexpr const char* kKcdsGroupLabel = "KCDS";

// Engine thread, once at the start of every frame: the mouse wheel's notches become presses of
// this frame.
void sample_wheel();

// Whether the input of an engine name (input_names.hpp) is held now: a keyboard key, a mouse
// button, a controller button, or a notch of the mouse wheel in this frame. Engine thread.
bool input_down(const std::string& name);

// Whether any input bound to the action (the player's choice, else its default) is held now.
// Engine thread.
bool held(const std::string& action);

}  // namespace kcds::runtime::keybinds
