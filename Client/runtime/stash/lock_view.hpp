// Whether the game can show a container's lock in its lock-picking minigame.
//
// The minigame draws the lock of the container's animated model (a .cga or a .cdf character in
// the entity's slot 0); a static mesh (.cgf, such as a wardrobe or a chest of drawers) has no
// place for one. The game's own stash script says so of its model property, and the game never
// locks such containers. Locked and pickable by a script, one opened the minigame's controls with
// no lock to pick, and the player could only stop.
#pragma once

#include <cctype>
#include <string>

namespace kcds::runtime::stash {

// `static_mesh`: the file of the static mesh in the entity's slot 0, empty when it shows none (a
// character or an animated model is there instead).
inline bool lock_can_be_shown(const std::string& static_mesh) {
  if (static_mesh.size() < 4) {
    return true;
  }
  std::string extension = static_mesh.substr(static_mesh.size() - 4);
  for (char& letter : extension) {
    letter = char(std::tolower(static_cast<unsigned char>(letter)));
  }
  return extension != ".cgf";
}

}  // namespace kcds::runtime::stash
