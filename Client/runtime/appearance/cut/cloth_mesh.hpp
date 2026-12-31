// A piece's cloth made fit for the physics (fallen_piece.hpp).
//
// A cut passes vertices as closely as it likes, so the edges of the piece it takes off can be
// hundredths of a millimetre long, and beside an earlier cut two edges can lie as close together.
// The game's soft body joins points that lie close, which leaves edges with three triangles. It
// then numbers its edges wrongly and reads past them. So short edges are joined here first, in a
// way that leaves the cloth whole, then what still lies too close, and a triangle that no longer
// fits its neighbours is left out.
//
// A point pulled by too many edges at once starts to swing and throws the piece away as well: the
// physics gives every point the same weight. Such a point, in the middle of a small piece with all
// of the outline round it, passes edges on to its neighbours.
//
// Plain data, no game calls: any thread.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "cut_mesh.hpp"

namespace kcds::runtime::appearance::cut {

using ClothTriangle = std::array<std::uint32_t, 3>;

struct JoinedCloth {
  // For each point the one it now lies on, itself when it stayed. A point that no triangle has any
  // more lies on the nearest one that has some.
  std::vector<std::uint32_t> on;
  // The triangles by the points that stayed.
  std::vector<ClothTriangle> triangles;
};

struct ClothLimits {
  // The shortest edge, and how far apart points are at least, metres.
  float shortest = 0.004f;
  float close = 0.0001f;
  // The edges one point has at most, where the cloth's shape allows it.
  std::size_t edges = 8;
};

// Joins the ends of the edges that are too short, the shortest first. An edge stays when joining
// it would tear the cloth, fold it over where one could see it or make a part of it disappear.
// In what is left every triangle has three sides, and no edge has more than one triangle on each
// side.
JoinedCloth join_cloth(const std::vector<Vector3>& points,
                       const std::vector<ClothTriangle>& triangles, const ClothLimits& limits = {});

}  // namespace kcds::runtime::appearance::cut
