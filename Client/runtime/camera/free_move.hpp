// Free movement in the third person: the camera keeps its own heading, turned by the mouse only,
// and the body turns to the way the movement keys ask for and walks ahead. The back key turns the
// player round and they come towards the camera; a standing player can be looked at from any side.
//
// The game's third-person camera takes its heading from the body, and the game's back and side keys
// walk the body backwards and sideways. While free movement runs, the player's mouse turn
// (rotateyaw) goes to the camera's heading instead of the body, and the movement keys are kept
// here: the body is turned with the game's own turning action and walked with its forward action
// alone, so pace, sprint, stance and what other players see stay the game's.
//
// It is on while the third person shows, the player has chosen it (camera_setting.hpp), the server
// allows it and the body is free for it (Fit). A controller's sticks play as the game has them: the
// first stick movement gives the body back until the mouse or a movement key is used again.
//
// Engine thread.
#pragma once

#include "free_move_steps.hpp"

namespace kcds::runtime::camera::free_move {

using Logger = void (*)(const char* format, ...);
// Presses an action of the local player's input (its name, mode 1 press or 2 release, value; for
// rotateyaw to the right in the mouse's units, mouse_turn.hpp).
using Press = void (*)(const char* action, unsigned mode, float value);

void install(Press press, Logger logger);

// The server's word (ThirdPerson.setLimits), out of combat until it says otherwise.
void set_allowed(Allowed allowed);

// Every frame in a world, after the view was chosen. body: the local player's entity;
// keys_heard: the game has the focus and no text input or page takes its keys.
void frame(void* body, bool third_person, Fit fit, bool keys_heard);

// An action on its way to the local player's input. True when free movement took it and the game
// must not get it. blocked: the UI owns the input, presses do not reach the game.
bool take_action(const char* action, unsigned mode, float value, bool blocked);

// The heading the game's camera has this frame in the first person (degrees).
void hear_view(double heading_of_game);

// The same in the third person; gives the one to show instead, which is the same while free
// movement is off.
double view_heading(double heading_of_game);

// The world went away: the keys and the camera are forgotten, and the server's word.
void reset();

}  // namespace kcds::runtime::camera::free_move
