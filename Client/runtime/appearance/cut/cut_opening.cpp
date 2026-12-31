#include "cut_opening.hpp"

#include <algorithm>
#include <cmath>

namespace kcds::runtime::appearance::cut {
namespace {

// Moves smaller than this (metres) are left out.
constexpr float kLeastMove = 2e-5f;
constexpr int kMostSteps = 64;

Vector3 normal_of(const Source& source, const std::vector<float>& normals,
                  const Vector3& fallback) {
  Vector3 sum{};
  for (std::size_t part = 0; part < source.vertices.size(); ++part) {
    const std::size_t at = std::size_t(source.vertices[part]) * 3;
    if (at + 3 > normals.size()) {
      return fallback;
    }
    for (std::size_t axis = 0; axis < 3; ++axis) {
      sum[axis] += normals[at + axis] * source.shares[part];
    }
  }
  const float length = std::hypot(sum[0], sum[1], sum[2]);
  if (length < 1e-6f) {
    return fallback;
  }
  for (float& value : sum) {
    value /= length;
  }
  return sum;
}

float smooth(float value) {
  value = std::clamp(value, 0.0f, 1.0f);
  return value * value * (3.0f - 2.0f * value);
}

// How wide the cut stands open along the line: nothing at an end where the cloth still holds,
// full at an end that is cut through.
float width_at(const CutMesh& mesh, const CutLine& line, float share) {
  if (line.closed) {
    return 1.0f;
  }
  const float from_start = mesh.open_start ? 1.0f : std::sqrt(smooth(share * 2.0f));
  const float from_end = mesh.open_end ? 1.0f : std::sqrt(smooth((1.0f - share) * 2.0f));
  return std::min(from_start, from_end);
}

void add_move(Shape& shape, std::uint32_t vertex, const Vector3& move, float share) {
  const Vector3 part = {move[0] * share, move[1] * share, move[2] * share};
  if (std::hypot(part[0], part[1], part[2]) < kLeastMove) {
    return;
  }
  shape.vertices.push_back(vertex);
  shape.moves.push_back(part);
}

// A step parts the cloth up to the next one, so it waits until the blades are there too.
float step_length(const Opening& opening) {
  return opening.length / float(opening.steps.size() - 1);
}

}  // namespace

Opening make_opening(const CutMesh& mesh, const CutLine& line, const std::vector<float>& normals,
                     const OpeningSettings& settings) {
  Opening opening;
  opening.length = line_length(line);
  // Not over more than the line itself, or a short cut would go on long after its time.
  opening.lag = std::max(std::min(settings.lag, opening.length), 0.001f);
  const int steps = std::clamp(settings.steps, 2, kMostSteps);
  opening.steps.resize(std::size_t(steps));
  const std::size_t vertex_count = mesh.sources.size();
  std::vector<std::uint8_t> in_piece(vertex_count, 0);
  for (std::size_t corner = 0; corner < mesh.indices.size(); ++corner) {
    if (mesh.cut_off[corner / 3]) {
      in_piece[mesh.indices[corner]] = 1;
    }
  }
  const float gape = std::min(settings.gape, settings.gape_share * opening.length);
  const float softness = std::max(settings.softness, 0.001f);
  for (std::uint32_t vertex = 0; vertex < vertex_count; ++vertex) {
    const float* position = &mesh.positions[std::size_t(vertex) * 3];
    const float height = line.normal[0] * (position[0] - line.origin[0]) +
                         line.normal[1] * (position[1] - line.origin[1]) +
                         line.normal[2] * (position[2] - line.origin[2]);
    const Nearest nearest = nearest_on(line, project(line, position));
    if (std::fabs(height) > line.depth || nearest.distance > softness * 5.0f) {
      continue;
    }
    // A vertex on the line belongs to the side its triangles lie on; where the sides still hold
    // together it stays.
    const float side =
        nearest.distance > 1e-4f ? (nearest.side > 0.0f ? 1.0f : -1.0f) : float(mesh.sides[vertex]);
    if (side == 0.0f) {
      continue;
    }
    const float share = nearest.along / opening.length;
    const float fade = std::exp(-nearest.distance / softness);
    const float amount = width_at(mesh, line, share) * fade;
    const Vector3 normal = normal_of(mesh.sources[vertex], normals, line.normal);
    // Across the line, on the cloth's own surface.
    const float across[2] = {-nearest.direction[1] * side, nearest.direction[0] * side};
    Vector3 away{};
    float into = 0.0f;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      away[axis] = line.right[axis] * across[0] + line.up[axis] * across[1];
      into += away[axis] * normal[axis];
    }
    const float back = in_piece[vertex] ? settings.shrink : gape;
    const float outward = settings.lift + (in_piece[vertex] ? settings.lean : 0.0f);
    Vector3 move{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      move[axis] = ((away[axis] - normal[axis] * into) * back + normal[axis] * outward) * amount;
    }
    const float place = share * float(steps - 1);
    const int below = std::clamp(int(place), 0, steps - 2);
    const float above = std::clamp(place - float(below), 0.0f, 1.0f);
    add_move(opening.steps[std::size_t(below)], vertex, move, 1.0f - above);
    add_move(opening.steps[std::size_t(below) + 1], vertex, move, above);
  }
  return opening;
}

float tail_of(const Opening& opening) {
  return step_length(opening) + opening.lag;
}

std::vector<float> opening_weights(const Opening& opening, float progress) {
  std::vector<float> weights(opening.steps.size(), 0.0f);
  const float done = progress * opening.length;
  for (std::size_t step = 0; step < weights.size(); ++step) {
    weights[step] = smooth((done - step_length(opening) * float(step + 1)) / opening.lag);
  }
  return weights;
}

bool settled(const std::vector<float>& weights) {
  return std::all_of(weights.begin(), weights.end(), [](float weight) { return weight >= 1.0f; });
}

std::vector<float> moved_positions(const CutMesh& mesh, const Opening& opening,
                                   const std::vector<float>& weights) {
  std::vector<float> positions = mesh.positions;
  for (std::size_t step = 0; step < std::min(weights.size(), opening.steps.size()); ++step) {
    const Shape& shape = opening.steps[step];
    for (std::size_t index = 0; index < shape.vertices.size(); ++index) {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        positions[std::size_t(shape.vertices[index]) * 3 + axis] +=
            shape.moves[index][axis] * weights[step];
      }
    }
  }
  return positions;
}

}  // namespace kcds::runtime::appearance::cut
