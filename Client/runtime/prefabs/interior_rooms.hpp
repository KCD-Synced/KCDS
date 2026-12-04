// The rooms of a placed prefab that count as an interior, in the world.
//
// A building's template marks its rooms with trigger areas (a floor outline, points relative to
// the area's place, and a height) that an AreaUnion labelled "interior" joins
// ("area_union_member" links). A level's own buildings get those rooms from the level's
// precomputed AI data, which a prefab placed at run time has none of; this places the template's
// rooms where the prefab stands, so the player can be found inside one (prefab_interiors.hpp).
//
// Pure.
#pragma once

#include <array>
#include <string>
#include <vector>

namespace kcds::runtime::prefabs::rooms {

// A trigger area of a template: its place and turn (x, y, z, w) in the template's frame, its
// outline's points relative to that place, and its height.
struct Area {
  float position[3] = {};
  float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  std::vector<std::array<float, 3>> points;
  float height = 0.0f;
};

// A room in the world: its outline on the ground and how high it goes.
struct Room {
  std::vector<std::array<float, 2>> outline;
  float bottom = 0.0f;
  float top = 0.0f;
};

// How far below a room's floor the feet of someone standing in it may be (the outline is drawn a
// little above or below the floor's mesh).
constexpr float kFeetBelowFloor = 0.5f;

// The area placed by a prefab standing at `at`, turned by `turn` (x, y, z, w); an outline of
// fewer than three points is no room (an empty outline).
Room place(const Area& area, const float at[3], const float turn[4]);

// Whether a point (a player's feet) is inside the room.
bool inside(const Room& room, const float point[3]);

// The labels of an AreaUnion's Label property ("private; personal; interior;"), each trimmed.
std::vector<std::string> labels(const std::string& text);

}  // namespace kcds::runtime::prefabs::rooms
