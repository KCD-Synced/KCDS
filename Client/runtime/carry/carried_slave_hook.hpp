// A carried player's body enslaved to the carrier's animation (carry/carried_slave.hpp): the
// game's slave database lookup, hooked. Engine thread.
#pragma once

#include <cstdint>

namespace kcds::game_client {

// Hooks the game's slave database lookup; logs whether it could.
void install_carried_slave();

// The players' bodies in this game, given each frame before anything picks one up: its entity
// id, its player and whether it is a woman's (the local player's own and every replica).
void begin_player_bodies();
void note_player_body(std::uint32_t entity, std::uint32_t player, bool female);

}  // namespace kcds::game_client
