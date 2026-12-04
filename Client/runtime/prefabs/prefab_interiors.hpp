// A placed prefab's rooms count as an interior: the local player inside one has the game's
// "interior" context, as in a level's own building.
//
// The game finds a player in a building's rooms through the level's precomputed AI data (the
// rooms' outlines and the unions that label them); a prefab placed at run time is in none, so the
// game never gave a player inside a placed house the context (the voice stayed outdoors, the
// horse could be called inside). This module reads the rooms an AreaUnion labelled "interior"
// joins from the template (interior_rooms.hpp), keeps them where the prefab stands, and while
// the player's feet are in one holds the context on them (world/interior.hpp hold).
//
// Engine thread.
#pragma once

#include <string>

namespace kcds::runtime::prefabs::interiors {

using Logger = void (*)(const char* format, ...);

void install(Logger logger);

// The prefab built as `name` from a template whose XML node of objects is `objects`, standing at
// `at`, turned by `turn` (x, y, z, w): its interior rooms are kept; the number kept.
int add(const std::string& name, void* objects, const float at[3], const float turn[4]);

// The prefab built as `name` is taken away: its rooms go with it.
void remove(const std::string& name);

// Holds or lets go of the context as the local player's feet are in a room or not.
void frame();

// A world is left: every prefab's rooms go.
void reset();

}  // namespace kcds::runtime::prefabs::interiors
