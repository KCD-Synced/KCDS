// Walking by the camera while it turns round the player (third_person.hpp, looking around): the
// forward key walks where the camera looks, the others to its sides and towards it. The body turns
// that way and always walks forward.
//
// The player's own movement actions are kept back (take) and the game gets a forward press and its
// own turning action instead, through the player's input, so what holds the player still (cuffs, a
// script, the chat) holds these too.
//
// Engine thread.
#pragma once

namespace kcds::runtime::camera::walk_by_view {

// Presses a player action (its name, mode 1 press and 2 release, value).
using Press = void (*)(const char* action, unsigned mode, float value);

void install(Press press);

// A movement action of the local player's input: true when it is kept back.
bool take(const char* action, unsigned mode, float value);

// Whether the action passing through the player's input now is one of ours.
bool sending();

// Every frame. wanted: the camera turns round a player on foot who may walk. camera and player:
// where each looks (degrees from +Y, to the left); the body follows the player's own look as it
// sets off. pixel_turn: how
// far the game turns for a pixel of the mouse (degrees), which its turning action counts in.
void frame(bool wanted, float camera, float player, float seconds, float pixel_turn);

// The window lost the focus or the world went: no key is held any more.
void forget_keys();

}  // namespace kcds::runtime::camera::walk_by_view
