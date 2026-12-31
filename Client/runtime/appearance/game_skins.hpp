// The game's skin files as the player's own game has them, and skins of ours beside them.
//
// Engine thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kcds::runtime::appearance::game_skins {

// The game's CryPak, once it has one.
void set_pak(void* pak);

inline constexpr std::size_t kMostFileBytes = 64 * 1024 * 1024;

// The file at a game path; empty when there is none or it is longer than `most` bytes.
std::vector<std::uint8_t> read(const std::string& path, std::size_t most = kMostFileBytes);

// Whether one more file may be mounted now. When many are at once, the next one waits for room.
bool room();

// `bytes` as the file objects/<file>, which no file before may have been called: the game keeps
// every model it has loaded by its name. The game path, or empty.
std::string mount(const std::string& file, const std::vector<std::uint8_t>& bytes);

// The game has loaded the file mounted at `path`, or has no more use for it: its bytes are freed
// some seconds later. The path can't be read or loaded any more then.
void release(const std::string& path);

// Once a frame, also in the menus.
void free_released();

}  // namespace kcds::runtime::appearance::game_skins
