// The game's own prefabs placed at run time (World Architect): a house, a wall, a
// well, any template of IPL_GameData.pak's Prefabs/**.xml, built where the server puts it.
//
// WHGame 1.5.5 builds a prefab at run time as the RuntimePrefab entity class does: the script
// binding Game.SpawnPrefab reads the template's GUID and calls the prefab
// manager's spawner (on the game global 's + 336) for the entity, which builds
// the template once and lays its brushes as render nodes at the entity's place.
// Game.DeletePrefab takes them away again.
//
// The game's own run-time path leaves three things out that a placed building needs, and this
// module puts them in:
//   - A brush whose RndFlags value is wider than 32 bits (a house's main mesh,
//     RndFlags="180060000408") is read as ffffffff: hidden and without physics.
//     Such brushes get kBrushFlags in the built template before it is laid.
//   - Brushes laid at run time are left to the on-demand physics, which never comes
//     for them, and the body CBrush::Physicalize builds for a building's mesh came out without
//     parts of it (a house's ground floor, a shed's walls; KCDS #25): each brush whose mesh has
//     physics geometry collides through an unseen static entity of its mesh where it stands
//     (drawn with nothing, the brush keeps drawing the building), as a Prop's mesh does; a brush
//     without one is physicalized at once (CBrush slot 33).
//   - The builder refuses a template that holds another prefab (stops at a nested
//     "Prefab" object: a house's doors). While such a template is first built, its nested
//     prefabs' Type reads "" (the read-only XML node's getAttr is hooked for that call), so the
//     builder passes over them; each is then built from its own template in the holder's frame.
//
// Engine thread.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace kcds::runtime::prefabs {

using Logger = void (*)(const char* format, ...);

// Finds the game's prefab functions; false when one is missing (prefabs are then not built).
bool install(Logger logger);

// The template GUID of a prop model naming a game prefab ("prefab:<GUID>", ";nodoors" after it
// for one built without its doors), empty for any other model.
std::string template_of(const std::string& model);

// Whether a prefab model is built with the doors it holds (no ";nodoors").
bool with_doors(const std::string& model);

// Builds the prefab whose template has that GUID at the place and turn (x, y, z, w) as an entity
// named `name`; false when the template is unknown, refused or the game's functions are missing.
// Without `doors`, the prefabs it holds that are doors (hold an AnimDoor) are left out: a house
// then has open doorways for doors of a script's own.
bool spawn(const std::string& name, const std::string& guid, const float position[3],
           const float rotation[4], bool doors = true);

// How many prefabs spawn has built so far: what was looked for among a prefab's entities before
// it stood can be looked for again when this grows.
std::uint64_t builds();

// Whether spawn is building a prefab right now: an entity the game makes meanwhile (a pot's
// ladle, the cups on a table) belongs to the placed prefab, not to the level.
bool building();

// Takes away the prefab built as `name` and its entity; nothing when there is none.
void remove(const std::string& name);

// A brush of a template, for a preview: its mesh (the object's "Prefab" attribute, as the brush
// reader takes it) and its place and turn (x, y, z, w) in the template's frame.
struct Piece {
  std::string mesh;
  float position[3] = {};
  float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};

// The brushes and entity models (a door's) of the template whose GUID is `guid` and of the
// prefabs it holds (one level in), in the template's order, at most `max`; none when the template
// is unknown.
std::vector<Piece> pieces(const std::string& guid, std::size_t max);

}  // namespace kcds::runtime::prefabs
