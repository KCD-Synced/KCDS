// The game's own scripts (the concept modules its quests and world systems are written in) as a
// server world starts them: the ones the server blocks (server.json blockedScripts) never start.
#pragma once

#include <string>
#include <vector>

namespace kcds::runtime::campaign {

using Logger = void (*)(const char* format, ...);

// Hooks the activation of the game's script modules (`activate_module`, a module's own
// activation, which also starts the modules inside it). False when it is missing.
bool install(void* activate_module, Logger logger);

// The server's blocked scripts, before the world loads (its modules start while it loads).
void set_blocked(const std::vector<std::string>& paths);

}  // namespace kcds::runtime::campaign
