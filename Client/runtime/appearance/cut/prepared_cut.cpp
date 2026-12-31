#include "prepared_cut.hpp"

#include <algorithm>
#include <utility>

#include "skin_rewrite.hpp"

namespace kcds::runtime::appearance::cut {

PreparedCut prepare_cut(const std::vector<std::uint8_t>& skin, const CutLine& line,
                        const OpeningSettings& settings, bool animate) {
  PreparedCut prepared;
  SkinSurface surface;
  if (!read_surface(skin, surface) ||
      !cut_mesh(surface.positions, surface.indices, line, prepared.mesh)) {
    return prepared;
  }
  prepared.opening = make_opening(prepared.mesh, line, surface.normals, settings);
  prepared.opened = moved_positions(prepared.mesh, prepared.opening,
                                    std::vector<float>(prepared.opening.steps.size(), 1.0f));
  prepared.uncovered = uncovered_by(prepared.mesh, prepared.opened);
  prepared.settled_file = settled_skin(skin, prepared.mesh, prepared.opened);
  refit::SkinFile file;
  if (prepared.settled_file.empty() || !refit::read_skin(skin, file)) {
    return prepared;
  }
  std::vector<refit::Joint> joints = file.joints;
  prepared.path =
      std::make_shared<const BladePath>(blade_path(std::move(file), prepared.mesh, line));
  if (!animate) {
    return prepared;
  }
  std::vector<NamedShape> shapes;
  for (std::size_t step = 0; step < prepared.opening.steps.size(); ++step) {
    prepared.shapes.emplace_back();
    if (prepared.opening.steps[step].vertices.empty()) {
      // A line that ends beyond the cloth moves nothing there.
      continue;
    }
    prepared.shapes.back() = "#kcds_cut_" + std::to_string(step);
    shapes.push_back({prepared.shapes.back(), &prepared.opening.steps[step]});
  }
  prepared.opening_file = rewrite_skin(skin, prepared.mesh, shapes);
  prepared.piece_falls = std::find(prepared.mesh.cut_off.begin(), prepared.mesh.cut_off.end(),
                                   std::uint8_t(1)) != prepared.mesh.cut_off.end();
  if (prepared.piece_falls && !prepared.opening_file.empty()) {
    prepared.joints = std::move(joints);
  }
  return prepared;
}

std::vector<float> shaped_by(const std::vector<std::uint8_t>& skin, std::vector<float> positions,
                             const std::vector<std::pair<std::string, float>>& weights) {
  std::vector<ReadShape> shapes;
  if (weights.empty() || !read_shapes(skin, shapes)) {
    return positions;
  }
  for (const ReadShape& one : shapes) {
    const auto weight = std::find_if(weights.begin(), weights.end(),
                                     [&](const auto& known) { return known.first == one.name; });
    if (weight == weights.end()) {
      continue;
    }
    for (std::size_t at = 0; at < one.shape.vertices.size(); ++at) {
      const std::size_t vertex = std::size_t(one.shape.vertices[at]) * 3;
      for (std::size_t axis = 0; axis < 3 && vertex + 3 <= positions.size(); ++axis) {
        positions[vertex + axis] += one.shape.moves[at][axis] * weight->second;
      }
    }
  }
  return positions;
}

}  // namespace kcds::runtime::appearance::cut
