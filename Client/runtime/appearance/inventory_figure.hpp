// The player's figure in the inventory wears what the player's body wears. The game dresses it by
// itself in the same clothes, so each of its skins that is cut or reshaped on the body
// (cut/worn_cut.hpp, shape/worn_shape.hpp) is put on it too, with the same weights and lengths of
// bones. Nothing is made for it, and all its skins change in one frame.
//
// Engine thread.
#pragma once

#include <cstdint>

namespace kcds::runtime::appearance::inventory_figure {

// Every frame, after the cuts and shapes of the bodies: `figure` is the figure's entity, null while
// no inventory is open, and `body` that of the player `player`.
void show(void* figure, void* body, std::uint32_t player);

// The world is left and the figure with it.
void reset();

}  // namespace kcds::runtime::appearance::inventory_figure
