// The Asset/Animation Studio's scene: World Architect's local mode (developer mode,
// no server, never on a server's world) with KCDS_ASSET_STUDIO=1 loads no game map, only the
// studio's own level kcds_studio (Dev/tools/assets/kcds_studio/make_studio_level.py): a flat
// 128 m floor and nothing else. The player is put in its middle once the world is ready.
//
// Nothing is ever written into the game's install folder (a Microsoft Store / Xbox Game Pass
// install is read-only): the level is listed by a marker pack in KCDS's own folder and its bytes
// come from memory (studio_discovery.hpp).
//
// requested() any thread; stage_player() engine thread; the level's calls any thread.
#pragma once

#include <string>

#include "studio_discovery.hpp"

namespace kcds::runtime::studio {

// The studio's own level, which only the local mode names.
inline constexpr const char* kLevel = "kcds_studio";

// Whether the start asked for the studio (KCDS_ASSET_STUDIO=1 in the game's environment). The
// local mode decides whether it runs at all.
bool requested();

// Mounts the studio's marker pack (Levels/kcds_studio/level.pak, in %LOCALAPPDATA%\KCDS\markers\
// studio) with the mod paks, before the game's scan of its levels, so the level is listed on every
// install (read-only ones too), for a start in the tool and for one from the main menu. `pak` is
// the game's CryPak and `binding_root` its mod paks' root (runtime_branding.cpp
// mount_branding_pak).
void mount_marker(void* pak, const char* binding_root);

// Makes the studio's level Ready (studio_discovery.hpp): checks the game's in-memory pak support,
// then hands the game the level from memory (assets/memory_paks): the .kcdsasset
// %LOCALAPPDATA%\KCDS\studio\kcds_studio.kcdsasset sealed for this machine when there is one
// (a developer's), else the level made from the player's own game files (studio_level.hpp), and
// that the game lists it (the marker pack; when that was not mounted at startup, a later rescan of
// its levels is asked for). True when Ready, kept for the session (a repeated call does nothing).
// False otherwise: level_error() says why, and a failure that is only a wait for the rescan can be
// asked again in a moment. Nothing is written to the game's folder.
bool provide_level();

// The same at the game's start, before the marker pack could be mounted: only the level's bytes
// are handed over, no rescan is asked for. The result is checked later (level_ready, world_gate).
bool provide_level_early();

// Where the level is (studio_discovery.hpp), whether it is Ready, and the reason of the last
// failure as text (empty when there is none).
LevelState level_state();
bool level_ready();
std::string level_error();

// What a studio world's start finds: the level Ready, a wait (the game's listing is on its way;
// bounded), or failed for good (for this world), with `now` in seconds. Asks again once a second.
enum class Gate { Ready, Waiting, Failed };
Gate world_gate(double now);

// A start of the studio failed: logs the reason and leaves a notice for the player (take_notice),
// shown once by the server browser.
void report_failure(const std::string& reason);
// Leaves any notice for the player (a tool of the menu that could not start), shown once.
void post_notice(const std::string& message);
std::string take_notice();

// Puts the local player in the middle of the studio's floor, once per world.
void stage_player(void* local_entity);

// Every frame in the studio's world: until the game has its calendar and weather, sets the
// studio's light once, noon with the clock stopped and a cloudless sky (the world clock and
// weather calls the server's time and weather use, Client/runtime/world).
void keep_light();

// The studio's Leave (engine thread): the next studio world stages the player and sets its light
// again, and the studio's console variables go back to the game's (studio_floor.hpp leave).
void leave();

}  // namespace kcds::runtime::studio
