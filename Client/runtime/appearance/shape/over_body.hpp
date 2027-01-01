// Keeps clothes over the body that grows under them.
//
// Body and clothes get the same moves, each at its own vertices. Clothes have fewer of them, so
// where the body grows round their triangles stay flat and the skin comes through. A triangle over
// a place of the body is moved out until it lies over it as far as before.
//
// Plain data, no game calls: any thread.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "../cut/skin_rewrite.hpp"
#include "hung_things.hpp"

namespace kcds::runtime::appearance::shape {

// How far a part of a layer, by the name of its shape, moves each vertex of a skin.
struct PartMoves {
  std::string shape;
  std::vector<std::array<float, 3>> moves;
  // How much of a further move each vertex takes, 0 to 1 (shape_file.hpp apart_from_folds).
  std::vector<float> gives;
  // What hangs on the skin and goes in one piece (hung_things.hpp), null for nothing.
  std::shared_ptr<const HungThings> hung = nullptr;
  bool whole_body = false;
};

// Moves the vertices of `cloth` further where a part that moves both would bring `body` through it.
// Cloth that lies inside the body already stays as deep. Cloth at a rim or in a fold moves little,
// since the skin next to it knows nothing of it and the seam between them has to stay closed.
void keep_over_body(const cut::SkinSurface& body, const std::vector<PartMoves>& body_parts,
                    const cut::SkinSurface& cloth, std::vector<PartMoves>& cloth_parts);

}  // namespace kcds::runtime::appearance::shape
