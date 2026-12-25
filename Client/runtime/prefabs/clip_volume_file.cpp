#include "clip_volume_file.hpp"

#include <cmath>
#include <cstring>

namespace kcds::runtime::prefabs::clip_volume_file {
namespace {

constexpr char kSignature[4] = {'C', 'r', 'C', 'h'};
constexpr std::uint32_t kVersion = 0x746;
constexpr std::size_t kHeaderSize = 16;
constexpr std::size_t kEntrySize = 16;
constexpr std::uint16_t kDataStreamChunk = 0x1016;
constexpr std::uint16_t kExportFlagsChunk = 0x1015;
constexpr std::uint16_t kTreeChunk = 0x3009;
constexpr std::uint16_t kTreeVersion = 1;
constexpr std::size_t kStreamHeadSize = 24;
constexpr std::int32_t kStreamPositions = 0;
constexpr std::int32_t kStreamIndices = 5;
constexpr std::int32_t kStreamPackedVertices = 15;
// A point this near a plane lies on it.
constexpr double kOnPlane = 1e-4;

struct Chunk {
  std::uint16_t type = 0;
  std::uint16_t version = 0;
  std::uint32_t id = 0;
  std::vector<std::uint8_t> data;
};

template <class T>
T read_at(const std::vector<std::uint8_t>& bytes, std::size_t at) {
  T value{};
  std::memcpy(&value, bytes.data() + at, sizeof(T));
  return value;
}

template <class T>
void put(std::vector<std::uint8_t>& out, T value) {
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
  out.insert(out.end(), bytes, bytes + sizeof(T));
}

bool chunks_of(const std::vector<std::uint8_t>& file, std::vector<Chunk>& out) {
  if (file.size() < kHeaderSize || std::memcmp(file.data(), kSignature, sizeof(kSignature)) != 0 ||
      read_at<std::uint32_t>(file, 4) != kVersion) {
    return false;
  }
  const auto count = read_at<std::uint32_t>(file, 8);
  const auto table = read_at<std::uint32_t>(file, 12);
  if (table > file.size() || count > (file.size() - table) / kEntrySize) {
    return false;
  }
  for (std::uint32_t index = 0; index < count; ++index) {
    const std::size_t entry = table + index * kEntrySize;
    Chunk chunk;
    chunk.type = read_at<std::uint16_t>(file, entry);
    chunk.version = read_at<std::uint16_t>(file, entry + 2);
    chunk.id = read_at<std::uint32_t>(file, entry + 4);
    const auto size = read_at<std::uint32_t>(file, entry + 8);
    const auto offset = read_at<std::uint32_t>(file, entry + 12);
    if (offset > file.size() || size > file.size() - offset) {
      return false;
    }
    chunk.data.assign(file.begin() + offset, file.begin() + offset + size);
    out.push_back(std::move(chunk));
  }
  return true;
}

float half_to_float(std::uint16_t half) {
  const std::uint32_t sign = std::uint32_t(half & 0x8000u) << 16;
  std::uint32_t exponent = (half >> 10) & 0x1Fu;
  std::uint32_t mantissa = half & 0x3FFu;
  std::uint32_t bits = 0;
  if (exponent == 0) {
    if (mantissa != 0) {
      // A subnormal half: normalise it.
      exponent = 127 - 14;
      while ((mantissa & 0x400u) == 0) {
        mantissa <<= 1;
        --exponent;
      }
      mantissa &= 0x3FFu;
      bits = sign | (exponent << 23) | (mantissa << 13);
    } else {
      bits = sign;
    }
  } else if (exponent == 0x1F) {
    bits = sign | 0x7F800000u | (mantissa << 13);
  } else {
    bits = sign | ((exponent - 15 + 127) << 23) | (mantissa << 13);
  }
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

using Vec = std::array<double, 3>;
using Polygon = std::vector<Vec>;

Vec subtract(const Vec& a, const Vec& b) {
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
double dot(const Vec& a, const Vec& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Vec cross(const Vec& a, const Vec& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

struct Plane {
  Vec normal{};
  double distance = 0.0;
};

bool plane_of(const Polygon& polygon, Plane& out) {
  const Vec normal = cross(subtract(polygon[1], polygon[0]), subtract(polygon[2], polygon[0]));
  const double length = std::sqrt(dot(normal, normal));
  if (length < 1e-9) {
    return false;
  }
  out.normal = {normal[0] / length, normal[1] / length, normal[2] / length};
  out.distance = -dot(out.normal, polygon[0]);
  return true;
}

enum class Side { Front, Back, On, Spanning };

// Where a polygon lies against a plane; a spanning one is cut into its front and back parts.
Side classify(const Polygon& polygon, const Plane& plane, Polygon& front, Polygon& back) {
  std::vector<double> distances;
  bool any_front = false;
  bool any_back = false;
  for (const Vec& point : polygon) {
    const double distance = dot(plane.normal, point) + plane.distance;
    distances.push_back(distance);
    any_front = any_front || distance > kOnPlane;
    any_back = any_back || distance < -kOnPlane;
  }
  if (!any_front && !any_back) {
    return Side::On;
  }
  if (!any_back) {
    return Side::Front;
  }
  if (!any_front) {
    return Side::Back;
  }
  for (std::size_t index = 0; index < polygon.size(); ++index) {
    const Vec& a = polygon[index];
    const Vec& b = polygon[(index + 1) % polygon.size()];
    const double da = distances[index];
    const double db = distances[(index + 1) % polygon.size()];
    if (da >= -kOnPlane) {
      front.push_back(a);
    }
    if (da <= kOnPlane) {
      back.push_back(a);
    }
    if ((da > kOnPlane && db < -kOnPlane) || (da < -kOnPlane && db > kOnPlane)) {
      const double t = da / (da - db);
      const Vec cut = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
                       a[2] + (b[2] - a[2]) * t};
      front.push_back(cut);
      back.push_back(cut);
    }
  }
  return Side::Spanning;
}

// The splitting plane that cuts the fewest polygons and divides them most evenly.
bool choose_plane(const std::vector<Polygon>& polygons, Plane& out) {
  bool found = false;
  long best = 0;
  for (const Polygon& candidate : polygons) {
    Plane plane;
    if (!plane_of(candidate, plane)) {
      continue;
    }
    long spanning = 0;
    long front = 0;
    long back = 0;
    for (const Polygon& polygon : polygons) {
      Polygon unused_front;
      Polygon unused_back;
      switch (classify(polygon, plane, unused_front, unused_back)) {
        case Side::Front:
          ++front;
          break;
        case Side::Back:
          ++back;
          break;
        case Side::Spanning:
          ++spanning;
          break;
        case Side::On:
          break;
      }
    }
    const long score = spanning * 8 + (front > back ? front - back : back - front);
    if (!found || score < best) {
      found = true;
      best = score;
      out = plane;
    }
  }
  return found;
}

std::int32_t build(std::vector<Polygon> polygons, std::vector<Node>& tree, int depth) {
  Plane plane;
  if (polygons.empty() || depth > 256 || !choose_plane(polygons, plane)) {
    return -1;
  }
  std::vector<Polygon> front;
  std::vector<Polygon> back;
  for (const Polygon& polygon : polygons) {
    Polygon front_part;
    Polygon back_part;
    switch (classify(polygon, plane, front_part, back_part)) {
      case Side::Front:
        front.push_back(polygon);
        break;
      case Side::Back:
        back.push_back(polygon);
        break;
      case Side::Spanning:
        if (front_part.size() >= 3) {
          front.push_back(std::move(front_part));
        }
        if (back_part.size() >= 3) {
          back.push_back(std::move(back_part));
        }
        break;
      case Side::On:
        // On the node's own plane: the node stands for it.
        break;
    }
  }
  polygons.clear();
  const auto index = static_cast<std::int32_t>(tree.size());
  Node node;
  for (int axis = 0; axis < 3; ++axis) {
    node.normal[axis] = static_cast<float>(plane.normal[axis]);
  }
  node.distance = static_cast<float>(plane.distance);
  tree.push_back(node);
  const std::int32_t front_index = build(std::move(front), tree, depth + 1);
  const std::int32_t back_index = build(std::move(back), tree, depth + 1);
  tree[index].front = front_index;
  tree[index].back = back_index;
  return index;
}

}  // namespace

bool read_mesh(const std::vector<std::uint8_t>& file, Mesh& out) {
  std::vector<Chunk> chunks;
  if (!chunks_of(file, chunks)) {
    return false;
  }
  out = {};
  bool positions = false;
  bool indices = false;
  for (const Chunk& chunk : chunks) {
    if (chunk.type != kDataStreamChunk || chunk.data.size() < kStreamHeadSize) {
      continue;
    }
    const auto type = read_at<std::int32_t>(chunk.data, 4);
    const auto count = read_at<std::int32_t>(chunk.data, 8);
    const auto element = read_at<std::int32_t>(chunk.data, 12);
    if (count <= 0 || element <= 0 ||
        std::size_t(count) * std::size_t(element) > chunk.data.size() - kStreamHeadSize) {
      continue;
    }
    const std::size_t base = kStreamHeadSize;
    if (type == kStreamPositions && element == 12 && !positions) {
      for (std::int32_t index = 0; index < count; ++index) {
        std::array<float, 3> point{};
        std::memcpy(point.data(), chunk.data.data() + base + index * 12, 12);
        out.positions.push_back(point);
      }
      positions = true;
    } else if (type == kStreamPackedVertices && element >= 8 && !positions) {
      for (std::int32_t index = 0; index < count; ++index) {
        const std::size_t at = base + std::size_t(index) * std::size_t(element);
        out.positions.push_back({half_to_float(read_at<std::uint16_t>(chunk.data, at)),
                                 half_to_float(read_at<std::uint16_t>(chunk.data, at + 2)),
                                 half_to_float(read_at<std::uint16_t>(chunk.data, at + 4))});
      }
      positions = true;
    } else if (type == kStreamIndices && (element == 2 || element == 4) && !indices) {
      for (std::int32_t index = 0; index < count; ++index) {
        const std::size_t at = base + std::size_t(index) * std::size_t(element);
        out.indices.push_back(element == 2 ? read_at<std::uint16_t>(chunk.data, at)
                                           : read_at<std::uint32_t>(chunk.data, at));
      }
      indices = true;
    }
  }
  for (const std::uint32_t index : out.indices) {
    if (index >= out.positions.size()) {
      return false;
    }
  }
  return positions && indices && out.indices.size() >= 3;
}

std::vector<Node> build_tree(const Mesh& mesh) {
  std::vector<Polygon> polygons;
  for (std::size_t index = 0; index + 2 < mesh.indices.size(); index += 3) {
    Polygon polygon;
    for (std::size_t corner = 0; corner < 3; ++corner) {
      const auto& point = mesh.positions[mesh.indices[index + corner]];
      polygon.push_back({point[0], point[1], point[2]});
    }
    Plane plane;
    if (plane_of(polygon, plane)) {
      polygons.push_back(std::move(polygon));
    }
  }
  std::vector<Node> tree;
  build(std::move(polygons), tree, 0);
  return tree;
}

bool inside(const std::vector<Node>& tree, const float point[3]) {
  if (tree.empty()) {
    return false;
  }
  std::size_t index = 0;
  for (std::size_t steps = 0; steps <= tree.size(); ++steps) {
    const Node& node = tree[index];
    const float distance = node.normal[0] * point[0] + node.normal[1] * point[1] +
                           node.normal[2] * point[2] + node.distance;
    const std::int32_t next = distance > 0.0f ? node.front : node.back;
    if (next < 0) {
      return distance <= 0.0f;
    }
    if (std::size_t(next) >= tree.size()) {
      return false;
    }
    index = std::size_t(next);
  }
  return false;
}

std::vector<std::uint8_t> tree_chunk(const std::vector<Node>& tree) {
  std::vector<std::uint8_t> out;
  put<std::int32_t>(out, static_cast<std::int32_t>(tree.size()));
  for (const Node& node : tree) {
    put(out, node.normal[0]);
    put(out, node.normal[1]);
    put(out, node.normal[2]);
    put(out, node.distance);
    put(out, node.front);
    put(out, node.back);
  }
  return out;
}

std::vector<std::uint8_t> volume_file(const std::vector<std::uint8_t>& mesh_file,
                                      const std::vector<std::uint8_t>& model_file,
                                      const std::vector<Node>& tree) {
  std::vector<Chunk> chunks;
  std::vector<Chunk> model;
  if (!chunks_of(mesh_file, chunks) || !chunks_of(model_file, model)) {
    return {};
  }
  std::uint32_t next_id = 0;
  for (const Chunk& chunk : chunks) {
    next_id = chunk.id >= next_id ? chunk.id + 1 : next_id;
  }
  for (Chunk& chunk : model) {
    if (chunk.type == kExportFlagsChunk) {
      chunk.id = next_id++;
      chunks.push_back(std::move(chunk));
    }
  }
  Chunk tree_part;
  tree_part.type = kTreeChunk;
  tree_part.version = kTreeVersion;
  tree_part.id = next_id++;
  tree_part.data = tree_chunk(tree);
  chunks.push_back(std::move(tree_part));

  std::vector<std::uint8_t> out(kSignature, kSignature + sizeof(kSignature));
  put<std::uint32_t>(out, kVersion);
  put<std::uint32_t>(out, static_cast<std::uint32_t>(chunks.size()));
  put<std::uint32_t>(out, static_cast<std::uint32_t>(kHeaderSize));
  std::size_t offset = kHeaderSize + chunks.size() * kEntrySize;
  std::vector<std::uint8_t> data;
  for (const Chunk& chunk : chunks) {
    put<std::uint16_t>(out, chunk.type);
    put<std::uint16_t>(out, chunk.version);
    put<std::uint32_t>(out, chunk.id);
    put<std::uint32_t>(out, static_cast<std::uint32_t>(chunk.data.size()));
    put<std::uint32_t>(out, static_cast<std::uint32_t>(offset + data.size()));
    data.insert(data.end(), chunk.data.begin(), chunk.data.end());
    while (data.size() % 4 != 0) {
      data.push_back(0);
    }
  }
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

}  // namespace kcds::runtime::prefabs::clip_volume_file
