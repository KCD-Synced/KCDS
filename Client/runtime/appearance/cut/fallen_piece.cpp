#include "fallen_piece.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

#include "../groups.hpp"
#include "cloth_mesh.hpp"
#include "skin_rewrite.hpp"

namespace kcds::runtime::appearance::cut {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint16_t kMaterialChunk = 0x1014;
constexpr std::uint16_t kStreamChunk = 0x1016;
constexpr std::uint16_t kSubsetsChunk = 0x1017;
constexpr std::uint16_t kMeshChunk = 0x1000;
constexpr std::uint16_t kNodeChunk = 0x100B;
constexpr std::uint32_t kIndexStream = 5;
constexpr std::uint32_t kTangentStream = 6;
constexpr std::uint32_t kPackedStream = 15;
constexpr std::size_t kMaterialNameBytes = 128;
constexpr std::size_t kNodeNameBytes = 64;
constexpr std::size_t kMostVertices = 65535;
// The physics numbers a soft body's edges with 16 bits, two for each edge.
constexpr std::size_t kMostClothTriangles = 8000;
constexpr std::size_t kMostMaterials = 64;
constexpr std::uint32_t kWhite = 0xFFFFFFFF;
// How far each side of the collision's shell lies off the cloth, metres.
constexpr float kHalfThickness = 0.004f;

using Tangents = std::array<std::int16_t, 8>;

template <class T>
T get(const Bytes& bytes, std::size_t offset) {
  T value{};
  std::memcpy(&value, bytes.data() + offset, sizeof(value));
  return value;
}

template <class T>
void put(Bytes& bytes, const T& value) {
  const auto* first = reinterpret_cast<const std::uint8_t*>(&value);
  bytes.insert(bytes.end(), first, first + sizeof(value));
}

void put_text(Bytes& bytes, const std::string& text, std::size_t size) {
  const std::size_t kept = std::min(text.size(), size - 1);
  bytes.insert(bytes.end(), text.begin(), text.begin() + std::ptrdiff_t(kept));
  bytes.insert(bytes.end(), size - kept, 0);
}

// A float as an IEEE half-precision number; the piece is centred, so its size always fits.
std::uint16_t half_of(float value) {
  const std::uint16_t sign = std::signbit(value) ? 0x8000 : 0;
  const float size = std::fabs(value);
  if (!(size >= std::ldexp(1.0f, -24))) {
    return sign;
  }
  if (size >= 65504.0f) {
    return std::uint16_t(sign | 0x7BFF);
  }
  int exponent = 0;
  std::frexp(size, &exponent);
  // A number below 2^-14 has no leading one of its own: its steps stay 2^-24.
  const int step = std::max(exponent - 11, -24);
  const auto steps = std::uint32_t(std::lround(std::ldexp(size, -step)));
  // The leading one of `steps` raises the exponent by one, rounding up included.
  return std::uint16_t(sign | ((std::uint32_t(step + 24) << 10) + steps));
}

// One vertex of the piece.
struct Corner {
  Vector3 position{};
  std::array<float, 2> texture{};
  std::uint32_t colour = kWhite;
  Tangents tangents{};
};

struct PieceSubset {
  std::uint32_t first_index = 0;
  std::uint32_t index_count = 0;
  std::uint32_t first_vertex = 0;
  std::uint32_t vertex_count = 0;
  std::uint32_t material = 0;
};

struct Box {
  Vector3 low{};
  Vector3 high{};
};

Box box_of(const std::vector<Corner>& corners, std::size_t first, std::size_t count) {
  Box box;
  box.low.fill(std::numeric_limits<float>::max());
  box.high.fill(std::numeric_limits<float>::lowest());
  for (std::size_t corner = first; corner < first + count; ++corner) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      box.low[axis] = std::min(box.low[axis], corners[corner].position[axis]);
      box.high[axis] = std::max(box.high[axis], corners[corner].position[axis]);
    }
  }
  return box;
}

// The texel density (space by texture area) and the geometric mean of the triangles' areas, which
// the engine picks texture levels and levels of detail by.
void measure(const std::vector<Corner>& corners, const std::vector<std::uint16_t>& indices,
             float& density, float& mean_area) {
  double space = 0.0;
  double flat = 0.0;
  double logs = 0.0;
  std::size_t counted = 0;
  for (std::size_t at = 0; at + 2 < indices.size(); at += 3) {
    const Corner& a = corners[indices[at]];
    const Corner& b = corners[indices[at + 1]];
    const Corner& c = corners[indices[at + 2]];
    const double area = 0.5 * length_of(across(a.position, b.position, c.position));
    space += area;
    flat += 0.5 * std::fabs((b.texture[0] - a.texture[0]) * (c.texture[1] - a.texture[1]) -
                            (c.texture[0] - a.texture[0]) * (b.texture[1] - a.texture[1]));
    if (area > 0.0) {
      logs += std::log(area);
      ++counted;
    }
  }
  density = flat > 0.0 ? float(std::sqrt(space / flat)) : 1.0f;
  mean_area = counted > 0 ? float(std::exp(logs / double(counted))) : 0.0f;
}

Bytes stream_chunk(std::uint32_t type, std::size_t count, std::uint32_t element) {
  Bytes data;
  put(data, std::uint32_t(0));
  put(data, type);
  put(data, std::uint32_t(count));
  put(data, element);
  put(data, std::uint32_t(0));
  put(data, std::uint32_t(0));
  return data;
}

Bytes material_chunk(const std::string& material, std::uint32_t count) {
  Bytes data;
  put_text(data, material, kMaterialNameBytes);
  put(data, count);
  for (std::uint32_t part = 0; part < count; ++part) {
    // No collision from the file: the body gets its geometry from the piece's own triangles.
    put(data, std::int32_t(-1));
  }
  for (std::uint32_t part = 0; part < count; ++part) {
    const std::string name = "part" + std::to_string(part);
    data.insert(data.end(), name.begin(), name.end());
    data.push_back(0);
  }
  return data;
}

Bytes subsets_chunk(const std::vector<PieceSubset>& subsets, const std::vector<Corner>& corners,
                    float density) {
  Bytes data;
  // Flag 4: a texel density for each subset follows them.
  put(data, std::uint32_t(4));
  put(data, std::uint32_t(subsets.size()));
  put(data, std::uint64_t(0));
  for (const PieceSubset& subset : subsets) {
    const Box box = box_of(corners, subset.first_vertex, subset.vertex_count);
    Vector3 centre{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      centre[axis] = (box.low[axis] + box.high[axis]) * 0.5f;
    }
    put(data, subset.first_index);
    put(data, subset.index_count);
    put(data, subset.first_vertex);
    put(data, subset.vertex_count);
    put(data, subset.material);
    put(data,
        std::hypot(box.high[0] - centre[0], box.high[1] - centre[1], box.high[2] - centre[2]));
    put(data, centre);
  }
  for (std::size_t subset = 0; subset < subsets.size(); ++subset) {
    put(data, density);
  }
  return data;
}

Bytes mesh_chunk(const std::vector<Corner>& corners, std::size_t indices, std::size_t subsets,
                 const std::array<std::uint32_t, 16>& streams, std::uint32_t subsets_id,
                 float density, float mean_area) {
  Bytes data;
  // Flags 10: the texel density and the mean face area are given.
  put(data, std::uint32_t(10));
  put(data, std::uint32_t(0));
  put(data, std::uint32_t(corners.size()));
  put(data, std::uint32_t(indices));
  put(data, std::uint32_t(subsets));
  put(data, subsets_id);
  put(data, std::uint32_t(0));
  put(data, streams);
  put(data, std::array<std::uint32_t, 4>{});
  const Box box = box_of(corners, 0, corners.size());
  put(data, box.low);
  put(data, box.high);
  put(data, density);
  put(data, mean_area);
  put(data, std::array<std::uint32_t, 31>{});
  return data;
}

Bytes node_chunk(std::uint32_t mesh_id, std::uint32_t material_id) {
  Bytes data;
  put_text(data, "kcds_cut_piece", kNodeNameBytes);
  put(data, mesh_id);
  put(data, std::int32_t(-1));
  put(data, std::uint32_t(0));
  put(data, material_id);
  put(data, std::uint32_t(0));
  put(data, std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0});
  // The old place, turn and scale, which the engine no longer reads.
  put(data, std::array<float, 10>{});
  put(data, std::array<std::int32_t, 4>{-1, -1, -1, 0});
  return data;
}

Bytes write_model(const std::vector<Corner>& corners, const std::vector<std::uint16_t>& indices,
                  const std::vector<PieceSubset>& subsets, const std::string& material) {
  float density = 1.0f;
  float mean_area = 0.0f;
  measure(corners, indices, density, mean_area);
  std::uint32_t materials = 0;
  for (const PieceSubset& subset : subsets) {
    materials = std::max(materials, subset.material + 1);
  }
  Bytes packed = stream_chunk(kPackedStream, corners.size(), 16);
  Bytes tangents = stream_chunk(kTangentStream, corners.size(), sizeof(Tangents));
  for (const Corner& corner : corners) {
    for (const float value : corner.position) {
      put(packed, half_of(value));
    }
    put(packed, half_of(1.0f));
    put(packed, corner.colour);
    put(packed, half_of(corner.texture[0]));
    put(packed, half_of(corner.texture[1]));
    put(tangents, corner.tangents);
  }
  Bytes triangles = stream_chunk(kIndexStream, indices.size(), sizeof(std::uint16_t));
  for (const std::uint16_t index : indices) {
    put(triangles, index);
  }
  constexpr std::int32_t kMaterialId = 1;
  constexpr std::int32_t kSubsetsId = 2;
  constexpr std::int32_t kPackedId = 3;
  constexpr std::int32_t kTrianglesId = 4;
  constexpr std::int32_t kTangentsId = 5;
  constexpr std::int32_t kMeshId = 6;
  constexpr std::int32_t kNodeId = 7;
  std::array<std::uint32_t, 16> streams{};
  streams[kPackedStream] = kPackedId;
  streams[kIndexStream] = kTrianglesId;
  streams[kTangentStream] = kTangentsId;
  return chunk_file({
      {kMaterialChunk, 0x802, kMaterialId, material_chunk(material, materials)},
      {kSubsetsChunk, 0x800, kSubsetsId, subsets_chunk(subsets, corners, density)},
      {kStreamChunk, 0x800, kPackedId, std::move(packed)},
      {kStreamChunk, 0x800, kTrianglesId, std::move(triangles)},
      {kStreamChunk, 0x800, kTangentsId, std::move(tangents)},
      {kMeshChunk, 0x801, kMeshId,
       mesh_chunk(corners, indices.size(), subsets.size(), streams, kSubsetsId, density,
                  mean_area)},
      {kNodeChunk, 0x824, kNodeId, node_chunk(kMeshId, kMaterialId)},
  });
}

// The two directions of each vertex's tangent frame, turned as the body's joints turn them.
std::vector<float> directions_of(const Bytes& skin, std::size_t offset, std::size_t vertices,
                                 std::size_t which) {
  std::vector<float> directions;
  directions.reserve(vertices * 3);
  for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
    const auto frame = get<Tangents>(skin, offset + vertex * sizeof(Tangents));
    for (std::size_t axis = 0; axis < 3; ++axis) {
      directions.push_back(float(frame[which * 4 + axis]) / 32767.0f);
    }
  }
  return directions;
}

std::int16_t fraction(float value) {
  return std::int16_t(std::lround(std::clamp(value, -1.0f, 1.0f) * 32767.0f));
}

// Every triangle of the subset once more with vertices of its own, seen from the other side.
void add_backs(PieceSubset& subset, std::vector<Corner>& corners,
               std::vector<std::uint16_t>& indices) {
  for (std::uint32_t vertex = 0; vertex < subset.vertex_count; ++vertex) {
    Corner back = corners[subset.first_vertex + vertex];
    // The normal is the tangents' cross product times this sign.
    back.tangents[3] = std::int16_t(-back.tangents[3]);
    back.tangents[7] = std::int16_t(-back.tangents[7]);
    corners.push_back(back);
  }
  for (std::uint32_t at = 0; at < subset.index_count; at += 3) {
    for (const std::uint32_t corner : {2u, 1u, 0u}) {
      const std::uint16_t front = indices[subset.first_index + at + corner];
      indices.push_back(std::uint16_t(front + subset.vertex_count));
    }
  }
  subset.vertex_count *= 2;
  subset.index_count *= 2;
}

// The cloth's direction at each of its vertices, from the triangles around it.
std::vector<Vector3> cloth_normals(const std::vector<Vector3>& points,
                                   const std::vector<std::uint16_t>& triangles) {
  std::vector<Vector3> normals(points.size(), Vector3{});
  for (std::size_t at = 0; at + 2 < triangles.size(); at += 3) {
    const Vector3 normal =
        across(points[triangles[at]], points[triangles[at + 1]], points[triangles[at + 2]]);
    for (std::size_t corner = 0; corner < 3; ++corner) {
      Vector3& sum = normals[triangles[at + corner]];
      sum = moved(sum, normal, 1.0f);
    }
  }
  for (Vector3& normal : normals) {
    const float length = std::max(std::hypot(normal[0], normal[1], normal[2]), 1e-12f);
    for (float& value : normal) {
      value /= length;
    }
  }
  return normals;
}

// The closed shell: the cloth moved out to either side and a wall along every edge only one
// triangle has.
void add_shell(const std::vector<Vector3>& points, const std::vector<std::uint16_t>& triangles,
               FallenPiece& piece) {
  const std::vector<Vector3> normals = cloth_normals(points, triangles);
  for (const float side : {kHalfThickness, -kHalfThickness}) {
    for (std::size_t point = 0; point < points.size(); ++point) {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        piece.positions.push_back(points[point][axis] + normals[point][axis] * side);
      }
    }
  }
  const auto add = [&](std::size_t a, std::size_t b, std::size_t c) {
    for (const std::size_t vertex : {a, b, c}) {
      piece.indices.push_back(std::uint16_t(vertex));
    }
  };
  const std::size_t back = points.size();
  std::set<std::pair<std::uint16_t, std::uint16_t>> edges;
  for (std::size_t at = 0; at + 2 < triangles.size(); at += 3) {
    add(triangles[at], triangles[at + 1], triangles[at + 2]);
    add(back + triangles[at + 2], back + triangles[at + 1], back + triangles[at]);
    for (std::size_t side = 0; side < 3; ++side) {
      edges.insert({triangles[at + side], triangles[at + (side + 1) % 3]});
    }
  }
  for (const auto& [from, to] : edges) {
    if (edges.count({to, from}) == 0) {
      add(to, from, back + from);
      add(to, back + from, back + to);
    }
  }
}

// The vertices the physics joins into one: those on the same spot.
std::vector<std::uint32_t> joined(const std::vector<Corner>& corners) {
  std::map<Vector3, std::uint32_t> first;
  std::vector<std::uint32_t> result;
  result.reserve(corners.size());
  for (const Corner& corner : corners) {
    const auto number = std::uint32_t(result.size());
    result.push_back(first.emplace(corner.position, number).first->second);
  }
  return result;
}

// The cloth's triangles by the numbers of its vertices: on each spot the last one. The physics
// joins vertices that lie on exactly one spot and draws them all with the cloth, but only up to the
// highest number a triangle has.
std::vector<std::uint16_t> numbered(const std::vector<ClothTriangle>& triangles,
                                    const std::vector<std::uint32_t>& spots) {
  std::vector<std::uint16_t> last(spots.size());
  for (std::size_t vertex = 0; vertex < spots.size(); ++vertex) {
    last[spots[vertex]] = std::uint16_t(vertex);
  }
  std::vector<std::uint16_t> result;
  result.reserve(triangles.size() * 3);
  for (const ClothTriangle& triangle : triangles) {
    for (const std::uint32_t spot : triangle) {
      result.push_back(last[spot]);
    }
  }
  return result;
}

void add_cloth(const std::vector<Corner>& corners, const std::vector<std::uint16_t>& front,
               FallenPiece& piece) {
  if (front.size() / 3 > kMostClothTriangles) {
    return;
  }
  std::vector<std::uint32_t> spots = joined(corners);
  std::vector<Vector3> points;
  points.reserve(corners.size());
  for (const Corner& corner : corners) {
    points.push_back(corner.position);
  }
  std::vector<ClothTriangle> triangles;
  triangles.reserve(front.size() / 3);
  for (std::size_t at = 0; at + 2 < front.size(); at += 3) {
    triangles.push_back({spots[front[at]], spots[front[at + 1]], spots[front[at + 2]]});
  }
  const JoinedCloth cloth = join_cloth(points, triangles);
  for (std::uint32_t& spot : spots) {
    spot = cloth.on[spot];
  }
  Groups parts(corners.size());
  for (const ClothTriangle& triangle : cloth.triangles) {
    parts.join(triangle[0], triangle[1]);
    parts.join(triangle[0], triangle[2]);
  }
  for (const std::uint32_t spot : spots) {
    const Vector3& position = points[spot];
    piece.cloth.insert(piece.cloth.end(), position.begin(), position.end());
    piece.cloth_parts.push_back(int(parts.find(spot)));
  }
  piece.cloth_indices = numbered(cloth.triangles, spots);
}

float area_of(const std::vector<Vector3>& points, const std::vector<std::uint16_t>& triangles) {
  float area = 0.0f;
  for (std::size_t at = 0; at + 2 < triangles.size(); at += 3) {
    area += length_of(across(points[triangles[at]], points[triangles[at + 1]],
                             points[triangles[at + 2]])) *
            0.5f;
  }
  return area;
}

}  // namespace

std::vector<float> posed(const std::vector<float>& vectors,
                         const std::vector<refit::Influence>& influences,
                         const std::vector<refit::Matrix34>& moves, bool directions) {
  std::vector<float> result(vectors.size());
  for (std::size_t vertex = 0; vertex < vectors.size() / 3; ++vertex) {
    const float* from = &vectors[vertex * 3];
    float* to = &result[vertex * 3];
    float total = 0.0f;
    const refit::Influence& influence = influences[vertex];
    for (std::size_t part = 0; part < influence.joints.size(); ++part) {
      const float weight = influence.weights[part];
      if (weight <= 0.0f || influence.joints[part] >= moves.size()) {
        continue;
      }
      const refit::Matrix34& move = moves[influence.joints[part]];
      total += weight;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        const float* row = &move[axis * 4];
        const float shift = directions ? 0.0f : row[3];
        to[axis] += weight * (row[0] * from[0] + row[1] * from[1] + row[2] * from[2] + shift);
      }
    }
    const float length = directions ? std::hypot(to[0], to[1], to[2]) : total;
    if (length < 1e-6f) {
      std::copy(from, from + 3, to);
      continue;
    }
    for (std::size_t axis = 0; axis < 3; ++axis) {
      to[axis] /= length;
    }
  }
  return result;
}

FallenPiece fallen_piece(const std::vector<std::uint8_t>& skin, const CutMesh& mesh,
                         const std::vector<float>& opened,
                         const std::vector<refit::Matrix34>& moves, const std::string& material) {
  FallenPiece piece;
  const std::size_t vertices = mesh.sources.size();
  refit::SkinFile file;
  SkinLook look;
  if (opened.size() != vertices * 3 || !refit::read_skin(skin, file) ||
      file.influences.size() != vertices || moves.size() != file.joints.size() ||
      !read_look(skin, look) || look.indices != mesh.indices.size()) {
    return piece;
  }
  const std::vector<float> places = posed(opened, file.influences, moves, false);
  const std::vector<float> tangents =
      posed(directions_of(skin, look.tangents, vertices, 0), file.influences, moves, true);
  const std::vector<float> bitangents =
      posed(directions_of(skin, look.tangents, vertices, 1), file.influences, moves, true);
  std::vector<Corner> corners;
  std::vector<std::uint16_t> indices;
  // The front alone, for the collision and as cloth.
  std::vector<Vector3> cloth;
  std::vector<std::uint16_t> cloth_triangles;
  std::vector<std::uint16_t> front;
  std::vector<PieceSubset> subsets;
  for (const SkinSubset& subset : look.subsets) {
    if (subset.material >= kMostMaterials) {
      return FallenPiece{};
    }
    PieceSubset taken;
    taken.first_index = std::uint32_t(indices.size());
    taken.first_vertex = std::uint32_t(corners.size());
    taken.material = subset.material;
    // Each subset has vertices of its own, as the engine wants them.
    std::unordered_map<std::uint32_t, std::uint16_t> numbers;
    for (std::uint32_t at = subset.first; at < subset.first + subset.count; ++at) {
      if (!mesh.cut_off[at / 3]) {
        continue;
      }
      const std::uint32_t vertex = mesh.indices[at];
      const auto known = numbers.find(vertex);
      if (known != numbers.end()) {
        indices.push_back(known->second);
        continue;
      }
      if (2 * corners.size() - taken.first_vertex + 2 > kMostVertices) {
        return FallenPiece{};
      }
      Corner corner;
      const auto frame = get<Tangents>(skin, look.tangents + vertex * sizeof(Tangents));
      corner.tangents[3] = frame[3];
      corner.tangents[7] = frame[7];
      for (std::size_t axis = 0; axis < 3; ++axis) {
        corner.position[axis] = places[std::size_t(vertex) * 3 + axis];
        corner.tangents[axis] = fraction(tangents[std::size_t(vertex) * 3 + axis]);
        corner.tangents[4 + axis] = fraction(bitangents[std::size_t(vertex) * 3 + axis]);
      }
      corner.texture = get<std::array<float, 2>>(skin, look.texture + std::size_t(vertex) * 8);
      if (look.colours != 0) {
        corner.colour = get<std::uint32_t>(skin, look.colours + std::size_t(vertex) * 4);
      }
      const auto number = std::uint16_t(corners.size());
      numbers.emplace(vertex, number);
      corners.push_back(corner);
      indices.push_back(number);
    }
    taken.index_count = std::uint32_t(indices.size()) - taken.first_index;
    taken.vertex_count = std::uint32_t(corners.size()) - taken.first_vertex;
    if (taken.index_count == 0) {
      continue;
    }
    const std::size_t first_point = cloth.size();
    for (std::uint32_t vertex = 0; vertex < taken.vertex_count; ++vertex) {
      cloth.push_back(corners[taken.first_vertex + vertex].position);
    }
    for (std::uint32_t at = 0; at < taken.index_count; ++at) {
      const std::size_t vertex = indices[taken.first_index + at] - taken.first_vertex;
      cloth_triangles.push_back(std::uint16_t(first_point + vertex));
    }
    front.insert(front.end(), indices.begin() + std::ptrdiff_t(taken.first_index), indices.end());
    add_backs(taken, corners, indices);
    subsets.push_back(taken);
  }
  if (corners.empty()) {
    return FallenPiece{};
  }
  const Box box = box_of(corners, 0, corners.size());
  for (std::size_t axis = 0; axis < 3; ++axis) {
    piece.origin[axis] = (box.low[axis] + box.high[axis]) * 0.5f;
  }
  for (Corner& corner : corners) {
    corner.position = minus(corner.position, piece.origin);
  }
  for (Vector3& point : cloth) {
    point = minus(point, piece.origin);
  }
  piece.area = area_of(cloth, cloth_triangles);
  add_shell(cloth, cloth_triangles, piece);
  add_cloth(corners, front, piece);
  piece.model = write_model(corners, indices, subsets, material);
  return piece;
}

std::vector<int> nearest_of_parts(const std::vector<float>& cloth, const std::vector<int>& parts,
                                  const Vector3& place) {
  struct Spot {
    float distance = std::numeric_limits<float>::max();
    Vector3 place{};
  };
  const auto spot_of = [&](std::size_t vertex) {
    return Vector3{cloth[vertex * 3], cloth[vertex * 3 + 1], cloth[vertex * 3 + 2]};
  };
  std::map<int, Spot> nearest;
  for (std::size_t vertex = 0; vertex < parts.size(); ++vertex) {
    const Vector3 spot = spot_of(vertex);
    const float distance = std::hypot(spot[0] - place[0], spot[1] - place[1], spot[2] - place[2]);
    Spot& best = nearest[parts[vertex]];
    if (distance < best.distance) {
      best = {distance, spot};
    }
  }
  std::vector<int> vertices;
  for (std::size_t vertex = 0; vertex < parts.size(); ++vertex) {
    if (spot_of(vertex) == nearest[parts[vertex]].place) {
      vertices.push_back(int(vertex));
    }
  }
  return vertices;
}

}  // namespace kcds::runtime::appearance::cut
