// A quest item taken while there is no local player does not crash the game.
//
// When a quest takes back one of its items, the game checks whether the item is the local
// player's: it asks the game framework for the client actor and reads that actor's inventory
// (actor + 1640, through a small getter) without checking there is an actor (WHGame 1.5.6).
// While a player's world loads or is made again (joining, a world switch, a server restart),
// there is none for a moment, and a quest that took its item then crashed the game. The getter is
// hooked: with no actor it answers no inventory, as it already does for an actor without one.
//
// Any thread the getter runs on.
#pragma once

namespace kcds::runtime::inventory::no_player_inventory {

using Logger = void (*)(const char* format, ...);

// `actor_inventory`: the actor's inventory getter (its signature in
// session/session_guards_install.cpp). False when it is missing or could not be hooked.
bool install(void* actor_inventory, Logger logger);

}  // namespace kcds::runtime::inventory::no_player_inventory
