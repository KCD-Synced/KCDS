// No player body dies in a server world. The game kills a soul in one place: its death check,
// reached when a soul's health changed, kills it once the health is at 0 or below (the soul's
// death message, the actor killed, then the game over for the player). Immortality keeps a hit
// from going that far, but a bleeding wound drains a knocked-out body past it: the game then killed
// the local player in its own game (the view black, the HUD gone, no revive or knock-out reached
// it again), and only the game over that follows was refused. Hooked: for the local player and
// players' replicas the death is refused (knockout.hpp, refuse_death); every other soul is the
// game's.
#pragma once

namespace kcds::runtime::knockout::soul_death {

// `check` is the soul's death check (soul, killer soul); `is_replica` tells a replica's soul.
// False when the check is missing or the hook fails.
bool install(void* check, bool (*is_replica)(void* soul));

}  // namespace kcds::runtime::knockout::soul_death
