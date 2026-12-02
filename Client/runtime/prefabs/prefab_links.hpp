// The game's static links between the entities of a prefab placed at run time.
//
// A level ships the links between its entities (an AreaUnion and the trigger areas it joins, a
// house's home equipment) in WaitingLinks.xml, keyed by the entities' EntityGuids; the game reads
// them once at level load. A trigger area asks for them when it starts: one that a union joins
// ("area_union_member") becomes part of that union and takes its labels ("private; personal;
// interior"), which is how a house's rooms count as an interior. A prefab placed at run time has
// no such links, so a house whose interior label is on its AreaUnion (a city house) never counts
// as an interior: no "interior" context, outdoor light and fog inside.
//
// This module adds the links the template's objects hold (their EntityLinks) to the game's
// waiting links before the template's entities are spawned, under the EntityGuids the placed
// prefab gives them (game_prefabs.cpp).
//
// Engine thread.
#pragma once

#include <cstdint>

namespace kcds::runtime::prefabs::links {

using Logger = void (*)(const char* format, ...);

// Finds the game's waiting links and its string; false when one is missing (no links are added).
bool install(Logger logger);

// Adds the links among the built template's entities, read from the template's objects (its XML
// node of objects), under the EntityGuids the built template's entities hold; the number added.
// A link already added for the same two entities and name is not added again.
int add(std::uint8_t* built, void* objects);

}  // namespace kcds::runtime::prefabs::links
