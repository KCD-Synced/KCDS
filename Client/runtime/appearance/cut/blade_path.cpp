#include "blade_path.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>

#include "skin_rewrite.hpp"

namespace kcds::runtime::appearance::cut {
namespace {

constexpr std::size_t kPathPoints = 17;
// Cloth this near to a place of the line (metres) lies there; the outermost of it is taken.
constexpr float kNear = 0.02f;

Vector3 unit(Vector3 vector, const Vector3& otherwise) {
  const float length = std::sqrt(dot(vector, vector));
  if (length < 1e-6f) {
    return otherwise;
  }
  for (float& axis : vector) {
    axis /= length;
  }
  return vector;
}

Vector3 between(const Vector3& a, const Vector3& b, float share) {
  return {a[0] + (b[0] - a[0]) * share, a[1] + (b[1] - a[1]) * share, a[2] + (b[2] - a[2]) * share};
}

// On the line's plane, `metres` from its start, and the direction there.
std::pair<Point2, Point2> on_line(const CutLine& line, float metres) {
  std::vector<Point2> points = line.points;
  if (line.closed) {
    points.push_back(points.front());
  }
  Point2 direction{1.0f, 0.0f};
  Point2 place = points.front();
  for (std::size_t at = 1; at < points.size(); ++at) {
    const Point2 way{points[at][0] - points[at - 1][0], points[at][1] - points[at - 1][1]};
    const float length = std::hypot(way[0], way[1]);
    if (length < 1e-6f) {
      continue;
    }
    direction = {way[0] / length, way[1] / length};
    const float done = std::min(metres, length);
    place = {points[at - 1][0] + direction[0] * done, points[at - 1][1] + direction[1] * done};
    metres -= length;
    if (metres <= 0.0f) {
      break;
    }
  }
  return {place, direction};
}

Vector3 on_plane(const CutLine& line, const Point2& point) {
  Vector3 result{};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    result[axis] = line.right[axis] * point[0] + line.up[axis] * point[1];
  }
  return result;
}

// The unit turn whose axes are `x`, `y` and `z`, at right angles to each other.
std::array<float, 4> turn_of(const Vector3& x, const Vector3& y, const Vector3& z) {
  // The largest part is found first, so nothing is divided by a small one.
  const std::array<float, 4> parts{1 + x[0] - y[1] - z[2], 1 - x[0] + y[1] - z[2],
                                   1 - x[0] - y[1] + z[2], 1 + x[0] + y[1] + z[2]};
  const auto largest = std::max_element(parts.begin(), parts.end()) - parts.begin();
  const float half = std::sqrt(parts[std::size_t(largest)]) * 0.5f;
  const float share = 0.25f / half;
  const float xy = (x[1] + y[0]) * share;
  const float xz = (x[2] + z[0]) * share;
  const float yz = (y[2] + z[1]) * share;
  const float wx = (y[2] - z[1]) * share;
  const float wy = (z[0] - x[2]) * share;
  const float wz = (x[1] - y[0]) * share;
  switch (largest) {
    case 0:
      return {half, xy, xz, wx};
    case 1:
      return {xy, half, yz, wy};
    case 2:
      return {xz, yz, half, wz};
    default:
      return {wx, wy, wz, half};
  }
}

// `vector` moved by the point's joints; a direction only turns.
Vector3 moved(const PathPoint& point, const Vector3& vector, bool direction,
              const std::array<refit::Matrix34, 4>& moves) {
  Vector3 result{};
  float total = 0.0f;
  for (std::size_t part = 0; part < moves.size(); ++part) {
    const float weight = point.influence.weights[part];
    if (weight <= 0.0f) {
      continue;
    }
    total += weight;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const float* row = &moves[part][axis * 4];
      result[axis] += weight * (row[0] * vector[0] + row[1] * vector[1] + row[2] * vector[2] +
                                (direction ? 0.0f : row[3]));
    }
  }
  for (float& axis : result) {
    axis /= std::max(total, 1e-6f);
  }
  return result;
}

PathPoint moved(const PathPoint& point,
                const std::function<refit::Matrix34(std::size_t joint)>& move) {
  std::array<refit::Matrix34, 4> moves{};
  for (std::size_t part = 0; part < moves.size(); ++part) {
    if (point.influence.weights[part] > 0.0f) {
      moves[part] = move(point.influence.joints[part]);
    }
  }
  PathPoint result;
  result.place = moved(point, point.place, false, moves);
  result.along = moved(point, point.along, true, moves);
  result.out = moved(point, point.out, true, moves);
  return result;
}

}  // namespace

BladePath blade_path(refit::SkinFile skin, const CutMesh& mesh, const CutLine& line) {
  BladePath path;
  const std::size_t vertices = mesh.positions.size() / 3;
  if (vertices == 0 || mesh.sources.size() != vertices || line.points.size() < 2) {
    return path;
  }
  path.length = line_length(line);
  for (std::size_t at = 0; at < kPathPoints; ++at) {
    const auto [flat, direction] = on_line(line, path.length * float(at) / float(kPathPoints - 1));
    // The nearest cloth, or of all that is near the outermost.
    std::size_t taken = 0;
    float taken_away = std::numeric_limits<float>::max();
    float taken_height = 0.0f;
    for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
      const float* position = &mesh.positions[vertex * 3];
      const Vector3 from_plane{position[0] - line.origin[0], position[1] - line.origin[1],
                               position[2] - line.origin[2]};
      const float height = dot(from_plane, line.normal);
      if (std::fabs(height) > line.depth) {
        continue;
      }
      const Point2 place = project(line, position);
      const float away = std::max(std::hypot(place[0] - flat[0], place[1] - flat[1]), kNear);
      if (away < taken_away || (away == taken_away && height > taken_height)) {
        taken = vertex;
        taken_away = away;
        taken_height = height;
      }
    }
    PathPoint point;
    const Vector3 way = on_plane(line, flat);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      point.place[axis] = line.origin[axis] + way[axis] + line.normal[axis] * taken_height;
    }
    point.along = on_plane(line, direction);
    point.out = line.normal;
    // It goes with the joints the cloth there does.
    const Source& source = mesh.sources[taken];
    std::array<refit::Influence, 3> influences;
    for (std::size_t part = 0; part < influences.size(); ++part) {
      if (source.shares[part] > 0.0f) {
        if (source.vertices[part] >= skin.influences.size()) {
          return BladePath{};
        }
        influences[part] = skin.influences[source.vertices[part]];
      }
    }
    point.influence = mixed_influence(influences, source);
    path.points.push_back(point);
  }
  path.joints = std::move(skin.joints);
  return path;
}

BladeFrame blade_frame(const BladePath& path, float metres,
                       const std::function<refit::Matrix34(std::size_t joint)>& move) {
  const float last = float(path.points.size() - 1);
  const float at = std::clamp(metres / std::max(path.length, 1e-6f), 0.0f, 1.0f) * last;
  const auto before = std::size_t(at);
  const auto after = std::min(before + 1, path.points.size() - 1);
  const float share = at - float(before);
  const PathPoint from = moved(path.points[before], move);
  const PathPoint to = moved(path.points[after], move);
  const Vector3 out = unit(between(from.out, to.out, share), {0.0f, 0.0f, 1.0f});
  Vector3 along = between(from.along, to.along, share);
  const float leaning = dot(along, out);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    along[axis] -= out[axis] * leaning;
  }
  // A sharp corner of the line can leave nothing between its two directions.
  along = unit(along, unit(cross({0.0f, 0.0f, 1.0f}, out), {1.0f, 0.0f, 0.0f}));
  return {between(from.place, to.place, share), turn_of(along, cross(out, along), out)};
}

}  // namespace kcds::runtime::appearance::cut
