// The game's static links between the entities of a prefab placed at run time.
//
// A level ships the links between its entities (an AreaUnion and the trigger areas it joins, a
// house's home equipment) in WaitingLinks.xml, keyed by the entities' EntityGuids; the game reads
// them once at level load, and the AI module asks them when it takes an entity in (whether a
// house's equipment has an owner). A prefab placed at run time has no such links. (Its rooms
// count as an interior through prefab_interiors.hpp.)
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
