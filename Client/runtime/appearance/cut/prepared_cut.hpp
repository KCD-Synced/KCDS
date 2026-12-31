// Everything one cut in a worn skin needs, worked out before the blades start: the skin with the
// line cut and the shapes that open it, and the skin once the cut is done.
//
// Plain data, no game calls: any thread (it takes some hundredths of a second).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../refit/skin_file.hpp"
#include "blade_path.hpp"
#include "cut_mesh.hpp"
#include "cut_opening.hpp"
#include "uncovered.hpp"

namespace kcds::runtime::appearance::cut {

struct PreparedCut {
  CutMesh mesh;
  Opening opening;
  // The names of the opening's steps in the file, empty for a step that moves nothing.
  std::vector<std::string> shapes;
  // The mesh's vertices with the cut open.
  std::vector<float> opened;
  // The skin as the cut opens, and after it. Only animated cuts need the opening file.
  std::vector<std::uint8_t> opening_file;
  std::vector<std::uint8_t> settled_file;
  // The skin it was cut in when the shapes of the body were put in first; left to the caller.
  std::vector<std::uint8_t> shaped_file;
  // Joint names and parents for the pose captured when the cut opens fully.
  std::vector<refit::Joint> joints;
  bool piece_falls = false;
  // Where the blades go, for the hands that follow them.
  std::shared_ptr<const BladePath> path;
  // What the cut bares; its model, number and groups are left to the caller.
  Uncovered uncovered;
};

PreparedCut prepare_cut(const std::vector<std::uint8_t>& skin, const CutLine& line,
                        const OpeningSettings& settings = {}, bool animate = true);

// `positions` of the vertices of `skin`, moved by those of its shapes that have a weight.
std::vector<float> shaped_by(const std::vector<std::uint8_t>& skin, std::vector<float> positions,
                             const std::vector<std::pair<std::string, float>>& weights);

}  // namespace kcds::runtime::appearance::cut
