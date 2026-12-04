// A synced action whose partner's body is gone ends instead of crashing the game.
//
// While a body plays an action aligned to another (an attack or a hold the two play together),
// the game updates the alignment every frame: it looks the partner up by its entity id and reads
// its world turn and a joint without checking it is still there (WHGame 1.5.6). A partner that
// went away during the action (another player's replica taken down as they left or were made
// again) crashed the game in that update. The update is hooked: when the partner's entity is
// gone, the update answers that the alignment is over, and the game ends it as it ends any other.
//
// Engine thread.
#pragma once

namespace kcds::game_client {

// Hooks the alignment update; false (logged) when it is not found. MinHook must be initialized.
bool install_sync_partner_guard();

}  // namespace kcds::game_client
