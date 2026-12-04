// The materials an area's collision walls are drawn with.
//
// A wall is the game's primitive cube drawn with a material whose shader (Nodraw) draws nothing.
// The game's own nodraw material names no surface type, and the physics takes the surface its
// parts collide as from the material: steps and landings on such a wall sounded like water. Each
// wall gets a material of its own surface type instead (the game's Libs/MaterialEffects names,
// mat_wood, mat_rock, ...): the same nothing-drawing material file with that SurfaceType, put
// into the game's file system from memory the first time a wall asks for it.
//
// Engine thread.
#pragma once

#include <cstddef>
#include <string>

namespace kcds::runtime::props::walls {

inline constexpr std::size_t kMaxSurfaceBytes = 48;

// Whether a surface type name can be a wall's: "mat_" and lower-case letters, digits or "_".
inline bool valid_surface(const std::string& surface) {
  if (surface.size() <= 4 || surface.size() > kMaxSurfaceBytes || surface.rfind("mat_", 0) != 0) {
    return false;
  }
  for (const char c : surface) {
    const bool lower = c >= 'a' && c <= 'z';
    const bool digit = c >= '0' && c <= '9';
    if (!lower && !digit && c != '_') {
      return false;
    }
  }
  return true;
}

// The material a wall of that surface type is drawn with ("" or one not valid_surface:
// mat_default); the game's nodraw material when the file could not be put in.
std::string material_of(const std::string& surface);

}  // namespace kcds::runtime::props::walls
