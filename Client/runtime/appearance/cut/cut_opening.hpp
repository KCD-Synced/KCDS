// How a cut opens behind the scissors, as shapes the game blends each frame.
//
// A shape is a small move of some vertices; the mesh is drawn with every shape's move times its
// weight. The line is divided evenly by `steps` points and each of them has a shape that parts
// the cloth around it, fading to nothing at the points beside it. Raising the weights one after
// another opens the cut smoothly behind the blades, without touching the mesh again.
//
// The cloth parts along its own surface, away from the line, and its edges lift a little off the
// body. A piece the line cuts off leans further out.
//
// Plain math, no game calls: any thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "cut_mesh.hpp"

namespace kcds::runtime::appearance::cut {

struct Shape {
  // The vertices that move, ascending, and their moves in metres.
  std::vector<std::uint32_t> vertices;
  std::vector<Vector3> moves;
};

struct OpeningSettings {
  int steps = 16;
  // How far each side draws back at the widest place: a share of the line's length, up to so many
  // metres. A piece that is cut off keeps its size but for `shrink` metres.
  float gape_share = 0.075f;
  float gape = 0.022f;
  float shrink = 0.004f;
  // How far the edges lift off the body, metres.
  float lift = 0.006f;
  // How far a piece that is cut off leans out, metres.
  float lean = 0.02f;
  // The distance from the line at which the move has died down to a third, metres.
  float softness = 0.05f;
  // The length of line over which the cloth behind the blades opens, metres.
  float lag = 0.05f;
};

struct Opening {
  std::vector<Shape> steps;
  float length = 0.0f;
  float lag = 0.0f;
};

// `normals`: x y z for each vertex of the original mesh the cut mesh came from.
Opening make_opening(const CutMesh& mesh, const CutLine& line, const std::vector<float>& normals,
                     const OpeningSettings& settings);

// How far beyond the line's end the blades go until its last cloth is open, metres.
float tail_of(const Opening& opening);

// The weights of the steps, 0 to 1, when the blades have done `progress` (0 to 1) of the line.
// Past 1 the last steps go on opening; settled() says whether they are all open.
std::vector<float> opening_weights(const Opening& opening, float progress);
bool settled(const std::vector<float>& weights);

// The mesh's vertices with the steps at the given weights.
std::vector<float> moved_positions(const CutMesh& mesh, const Opening& opening,
                                   const std::vector<float>& weights);

}  // namespace kcds::runtime::appearance::cut
