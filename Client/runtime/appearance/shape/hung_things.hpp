// What hangs on clothes from joints of its own, such as a pouch on its straps, goes with a changed
// body in one piece: each place of the body goes its own way, which would bend the pouch and pull
// its parts from each other.
//
// Plain data, no game calls: any thread.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "../cut/skin_rewrite.hpp"
#include "shape_file.hpp"

namespace kcds::runtime::appearance::shape {

struct HungThings {
  // The vertices of one thing, each with the share of it that follows the thing's own joints. The
  // rest follows the body's: the upper end of a strap stays at the belt.
  using Thing = std::vector<std::pair<std::uint32_t, float>>;
  std::vector<Thing> things;
  // Places of the skin's vertices.
  std::vector<float> positions;
};

// The things on a skin with this surface, null for none. Only pieces apart from the rest of the
// mesh are among them, no larger than a bag: a hood's tail and a skirt bend with what they are sewn
// to.
std::shared_ptr<const HungThings> things_hung(const ShapeFile& file, const refit::SkinFile& skin,
                                              const cut::SkinSurface& surface);

// Gives every vertex of a thing the same move: nearly that of the place on its back that goes
// farthest, so what it lies on does not come through. That is often a skin of its own, but goes as
// the thing's back does.
void keep_whole(const HungThings& hung, std::vector<std::array<float, 3>>& moves);

}  // namespace kcds::runtime::appearance::shape
