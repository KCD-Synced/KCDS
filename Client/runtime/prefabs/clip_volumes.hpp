// The clip volumes of a placed prefab: its rooms as the game's own buildings have them (WHGame
// 1.5.5).
//
// A building's rooms are clip volumes: the stencil its lights and probes are kept to, and the test
// by which the game tells that the camera is inside a building and dims the sky and the sun in
// its global illumination (e_svoTI_IndoorSkyMultiplier, e_svoTI_IndoorSunMultiplier). A level's
// loader creates an entity's clip volume proxy (CEntity::CreateProxy, slot 76, type 15) when the
// entity's node holds <ClipVolume GeometryFileName=... Flags=.../>, and the proxy's SerializeXML
// (CClipVolumeProxy vtable slot 13) loads the file the level's export wrote (the volume's mesh and
// its BSP tree) and registers it with the 3D engine. A template's ClipVolume object holds only its
// model (SourceGeometry), so a placed prefab's ClipVolume entities had no proxy and the game saw
// no room in it: every placed house was lit as the outdoors.
//
// add() makes each volume's file from the template's model (clip_volume_file.hpp), serves it from
// memory in a pak under the level's folder (assets/memory_paks), creates and initialises the
// proxy (its Init, slot 8, keeps the entity at + 0x28 and has the engine create the volume) and
// hands it the node SerializeXML reads. A render node keeps the clip volume it stood in when it
// last moved (its volume at + 0xb0, its place at + 0xc8, bit 9 of + 0xd8), and the house's lights,
// probes and fog moved in before its volumes stood: they, and the lights KCDS shows around it, are
// put a centimetre up and back.
//
// The game's precomputed global illumination has no voxels of a placed building, so the sky
// still reaches a placed room through its walls: while the camera is inside a placed prefab's
// volume (its tree, clip_volume_file inside) the indoor multipliers are lowered further, and
// given back as soon as it leaves.
//
// Engine thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kcds::runtime::prefabs::clip_volumes {

using Logger = void (*)(const char* format, ...);

void install(Logger logger);

// The prefab built as `name`, its template's entities by EntityGuid (`guids`) and the template's
// XML node of objects: its clip volumes registered; the number registered.
int add(const std::string& name, const std::vector<std::uint64_t>& guids, void* objects);

// The prefab built as `name` is taken away: its volumes go with its entities.
void remove(const std::string& name);

// Lowers the indoor multipliers while the camera is in a placed prefab's room, else gives them
// back.
void frame();

// A world is left: no placed volume is left.
void reset();

}  // namespace kcds::runtime::prefabs::clip_volumes
