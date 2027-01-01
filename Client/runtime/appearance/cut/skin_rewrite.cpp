#include "skin_rewrite.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <numeric>
#include <utility>

namespace kcds::runtime::appearance::cut {
namespace {

using Bytes = std::vector<std::uint8_t>;
using refit::Chunk;

constexpr std::uint32_t kVersion = 0x746;
constexpr std::size_t kHeaderSize = 16;
constexpr std::size_t kEntrySize = 16;
// The chunks added get the numbers after the highest one.
constexpr std::int32_t kMostChunkId = 0x40000000;
constexpr std::size_t kMostVertices = 65535;

constexpr std::uint16_t kMesh = 0x1000;
constexpr std::uint16_t kStream = 0x1016;
constexpr std::uint16_t kSubsets = 0x1017;
constexpr std::uint16_t kBones = 0x2000;
constexpr std::uint16_t kPhysicalBones = 0x2001;
constexpr std::uint16_t kPhysicalShapes = 0x2003;
constexpr std::uint16_t kMorphs = 0x2002;
constexpr std::uint16_t kMorphsVersion = 0x802;
constexpr std::uint16_t kInnerFaces = 0x2004;
constexpr std::uint16_t kInnerVertices = 0x2005;
constexpr std::uint16_t kInnerMap = 0x2006;
constexpr std::uint16_t kBoneMeshes = 0x3004;

constexpr std::size_t kStreamHead = 24;
constexpr std::uint32_t kPositions = 0;
constexpr std::uint32_t kNormals = 1;
constexpr std::uint32_t kTexture = 2;
// Its fourth byte is no shade but the groups of vertices the game can hide.
constexpr std::uint32_t kColours = 3;
constexpr std::size_t kHidingGroups = 3;
// A number of a place or a normal beyond this, or none at all, is no part of a body, metres.
constexpr float kFarthest = 100.0f;
constexpr std::uint32_t kMoreColours = 4;
constexpr std::uint32_t kIndices = 5;
constexpr std::uint32_t kTangents = 6;
constexpr std::uint32_t kBoneMap = 9;

constexpr std::size_t kSubsetsHead = 16;
constexpr std::size_t kSubsetSize = 36;
constexpr std::size_t kMeshCounts = 8;
constexpr std::size_t kInnerHead = 32;
constexpr std::size_t kInnerSize = 64;
constexpr std::size_t kInnerPlace = 12;
constexpr std::size_t kInnerJoints = 36;
constexpr std::size_t kInnerWeights = 44;
constexpr std::size_t kBoneMeshHead = 32;
constexpr std::size_t kMorphHead = 48;
constexpr std::uint32_t kNoMesh = 0xFFFFFFFF;

template <class T>
T get(const Bytes& bytes, std::size_t offset) {
  T value{};
  std::memcpy(&value, &bytes[offset], sizeof(value));
  return value;
}

template <class T>
void put(Bytes& bytes, std::size_t offset, const T& value) {
  std::memcpy(&bytes[offset], &value, sizeof(value));
}

template <class T>
void append(Bytes& bytes, const T& value) {
  const auto* first = reinterpret_cast<const std::uint8_t*>(&value);
  bytes.insert(bytes.end(), first, first + sizeof(value));
}

struct Stream {
  std::uint32_t type = 0;
  std::size_t count = 0;
  std::size_t size = 0;
  std::size_t data = 0;
};

struct Skin {
  std::vector<Chunk> chunks;
  std::map<std::uint32_t, Stream> streams;
  std::vector<SkinSubset> subsets;
  std::size_t vertices = 0;
  std::size_t indices = 0;
  std::size_t inner_vertices = 0;
  std::size_t inner_map = 0;
  std::size_t inner_data = 0;
};

bool known_stream(const Stream& stream) {
  switch (stream.type) {
    case kPositions:
    case kNormals:
      return stream.size == 12;
    case kTexture:
      return stream.size == 8;
    case kColours:
      return stream.size > kHidingGroups && stream.size <= 16;
    case kMoreColours:
      return stream.size > 0 && stream.size <= 16;
    case kIndices:
      return stream.size == 2 || stream.size == 4;
    case kTangents:
      return stream.size == 16;
    case kBoneMap:
      return stream.size == 12;
    default:
      return false;
  }
}

bool read_stream(const Bytes& bytes, const Chunk& chunk, Skin& skin) {
  if (chunk.size < kStreamHead) {
    return false;
  }
  Stream stream;
  stream.type = get<std::uint32_t>(bytes, chunk.offset + 4);
  stream.count = get<std::uint32_t>(bytes, chunk.offset + 8);
  stream.size = get<std::uint32_t>(bytes, chunk.offset + 12);
  stream.data = chunk.offset + kStreamHead;
  // Two streams of one type would be two meshes.
  return known_stream(stream) && stream.count * stream.size <= chunk.size - kStreamHead &&
         skin.streams.emplace(stream.type, stream).second;
}

bool read_subsets(const Bytes& bytes, const Chunk& chunk, Skin& skin) {
  if (!skin.subsets.empty() || chunk.size < kSubsetsHead) {
    return false;
  }
  const std::size_t count = get<std::uint32_t>(bytes, chunk.offset + 4);
  if (count == 0 || count > 1024 || kSubsetsHead + count * kSubsetSize > chunk.size) {
    return false;
  }
  for (std::size_t index = 0; index < count; ++index) {
    const std::size_t at = chunk.offset + kSubsetsHead + index * kSubsetSize;
    skin.subsets.push_back({get<std::uint32_t>(bytes, at), get<std::uint32_t>(bytes, at + 4),
                            get<std::uint32_t>(bytes, at + 16)});
  }
  return true;
}

// The subsets must follow one another over all the indices, so that cut triangles stay together.
bool subsets_in_order(const Skin& skin) {
  std::size_t next = 0;
  for (const SkinSubset& subset : skin.subsets) {
    if (subset.first != next || subset.count % 3 != 0) {
      return false;
    }
    next += subset.count;
  }
  return next == skin.indices;
}

bool read_skin(const Bytes& bytes, Skin& skin) {
  if (!refit::read_chunks(bytes, skin.chunks)) {
    return false;
  }
  int meshes = 0;
  for (const Chunk& chunk : skin.chunks) {
    bool readable = true;
    if (chunk.type == kStream) {
      readable = read_stream(bytes, chunk, skin);
    } else if (chunk.type == kSubsets) {
      readable = read_subsets(bytes, chunk, skin);
    } else if (chunk.type == kMesh) {
      ++meshes;
      readable = chunk.size >= kMeshCounts + 12;
    } else if (chunk.type == kInnerVertices) {
      readable = chunk.size >= kInnerHead && (chunk.size - kInnerHead) % kInnerSize == 0;
      skin.inner_data = chunk.offset + kInnerHead;
      skin.inner_vertices = readable ? (chunk.size - kInnerHead) / kInnerSize : 0;
    } else if (chunk.type == kInnerMap) {
      skin.inner_map = chunk.offset;
    }
    if (!readable) {
      return false;
    }
  }
  for (const std::uint32_t type : {kPositions, kIndices, kBoneMap}) {
    if (skin.streams.count(type) == 0) {
      return false;
    }
  }
  skin.vertices = skin.streams[kPositions].count;
  skin.indices = skin.streams[kIndices].count;
  for (const auto& [type, stream] : skin.streams) {
    if (type != kIndices && stream.count != skin.vertices) {
      return false;
    }
  }
  for (const Chunk& chunk : skin.chunks) {
    if (chunk.type == kInnerMap && chunk.size < skin.vertices * 2) {
      return false;
    }
  }
  if (skin.inner_data != 0 && skin.inner_map == 0 && skin.inner_vertices < skin.vertices) {
    return false;
  }
  if (skin.inner_map != 0) {
    for (std::size_t vertex = 0; vertex < skin.vertices; ++vertex) {
      if (get<std::uint16_t>(bytes, skin.inner_map + vertex * 2) >= skin.inner_vertices) {
        return false;
      }
    }
  }
  return meshes == 1 && skin.vertices > 0 && skin.vertices <= kMostVertices &&
         skin.indices % 3 == 0 && subsets_in_order(skin);
}

bool untouched(const Source& source) {
  return source.shares[0] == 1.0f;
}

template <std::size_t Count>
void normalize(std::array<float, Count>& values, std::size_t first) {
  const float length = std::hypot(values[first], values[first + 1], values[first + 2]);
  if (length > 1e-6f) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      values[first + axis] /= length;
    }
  }
}

void put_weights(Bytes& out, std::size_t at, const refit::Influence& weights) {
  std::array<int, 4> parts{};
  int left = 255;
  for (std::size_t k = 3; k > 0; --k) {
    parts[k] = int(std::lround(weights.weights[k] * 255.0f));
    left -= parts[k];
  }
  parts[0] = std::max(left, 0);
  for (std::size_t k = 0; k < 4; ++k) {
    put(out, at + k * 2, weights.joints[k]);
    out[at + 8 + k] = std::uint8_t(parts[k]);
  }
}

class Writer {
 public:
  Writer(const Bytes& bytes, const Skin& skin, const CutMesh& mesh)
      : bytes_(bytes), skin_(skin), mesh_(mesh) {
    read_weights();
  }

  Bytes stream(const Chunk& chunk) const {
    const auto type = get<std::uint32_t>(bytes_, chunk.offset + 4);
    const Stream& stream = skin_.streams.at(type);
    const std::size_t count = type == kIndices ? mesh_.indices.size() : mesh_.sources.size();
    Bytes out(kStreamHead + count * stream.size);
    std::memcpy(out.data(), &bytes_[chunk.offset], kStreamHead);
    put(out, 8, std::uint32_t(count));
    for (std::size_t index = 0; index < count; ++index) {
      const std::size_t at = kStreamHead + index * stream.size;
      if (type == kIndices) {
        put_index(out, at, stream.size, mesh_.indices[index]);
        continue;
      }
      if (type == kPositions) {
        std::memcpy(&out[at], &mesh_.positions[index * 3], 12);
        continue;
      }
      const Source& source = mesh_.sources[index];
      // The heaviest source gives what cannot be mixed.
      std::memcpy(&out[at], element(stream, source.vertices[0]), stream.size);
      if (!untouched(source)) {
        mix_element(out, at, stream, index);
      }
    }
    return out;
  }

  Bytes subsets(const Chunk& chunk) const {
    Bytes out(bytes_.begin() + std::ptrdiff_t(chunk.offset),
              bytes_.begin() + std::ptrdiff_t(chunk.offset + chunk.size));
    std::size_t triangle = 0;
    for (std::size_t index = 0; index < skin_.subsets.size(); ++index) {
      const SkinSubset& old = skin_.subsets[index];
      const std::size_t first = triangle;
      std::uint32_t low = std::uint32_t(kMostVertices);
      std::uint32_t high = 0;
      while (triangle < mesh_.triangle_sources.size() &&
             mesh_.triangle_sources[triangle] < (old.first + old.count) / 3) {
        for (std::size_t corner = 0; corner < 3; ++corner) {
          low = std::min(low, mesh_.indices[triangle * 3 + corner]);
          high = std::max(high, mesh_.indices[triangle * 3 + corner]);
        }
        ++triangle;
      }
      const std::size_t at = kSubsetsHead + index * kSubsetSize;
      put(out, at, std::uint32_t(first * 3));
      put(out, at + 4, std::uint32_t((triangle - first) * 3));
      put(out, at + 8, triangle > first ? low : 0u);
      put(out, at + 12, triangle > first ? high - low + 1 : 0u);
    }
    return out;
  }

  Bytes mesh(const Chunk& chunk) const {
    Bytes out(bytes_.begin() + std::ptrdiff_t(chunk.offset),
              bytes_.begin() + std::ptrdiff_t(chunk.offset + chunk.size));
    put(out, kMeshCounts, std::uint32_t(mesh_.sources.size()));
    put(out, kMeshCounts + 4, std::uint32_t(mesh_.indices.size()));
    return out;
  }

  // One inner vertex per drawn one, so the map between them is the plain count.
  Bytes inner_vertices(const Chunk& chunk) const {
    Bytes out(kInnerHead + mesh_.sources.size() * kInnerSize);
    std::memcpy(out.data(), &bytes_[chunk.offset], kInnerHead);
    for (std::size_t vertex = 0; vertex < mesh_.sources.size(); ++vertex) {
      const Source& source = mesh_.sources[vertex];
      const std::size_t at = kInnerHead + vertex * kInnerSize;
      std::memcpy(&out[at], &bytes_[inner(source.vertices[0])], kInnerSize);
      std::memcpy(&out[at + kInnerPlace], &mesh_.positions[vertex * 3], 12);
      if (untouched(source)) {
        continue;
      }
      std::array<refit::Influence, 3> weights;
      for (std::size_t part = 0; part < 3; ++part) {
        const std::size_t from = inner(source.vertices[part]);
        std::memcpy(weights[part].joints.data(), &bytes_[from + kInnerJoints], 8);
        std::memcpy(weights[part].weights.data(), &bytes_[from + kInnerWeights], 16);
      }
      const refit::Influence mixed = mixed_influence(weights, source);
      std::memcpy(&out[at + kInnerJoints], mixed.joints.data(), 8);
      std::memcpy(&out[at + kInnerWeights], mixed.weights.data(), 16);
    }
    return out;
  }

  Bytes inner_map() const {
    Bytes out;
    for (std::size_t vertex = 0; vertex < mesh_.sources.size(); ++vertex) {
      append(out, std::uint16_t(vertex));
    }
    return out;
  }

  Bytes inner_faces() const {
    Bytes out;
    for (const std::uint32_t index : mesh_.indices) {
      append(out, std::uint16_t(index));
    }
    return out;
  }

  std::vector<Bytes> bone_meshes() const {
    std::map<std::uint16_t, std::vector<std::uint16_t>> held;
    for (std::size_t vertex = 0; vertex < mesh_.sources.size(); ++vertex) {
      const refit::Influence weights = weights_of(vertex);
      for (std::size_t k = 0; k < 4; ++k) {
        if (weights.weights[k] <= 0.0f) {
          continue;
        }
        auto& list = held[weights.joints[k]];
        if (list.empty() || list.back() != vertex) {
          list.push_back(std::uint16_t(vertex));
        }
      }
    }
    std::vector<Bytes> result;
    for (const auto& [joint, vertices] : held) {
      std::array<float, 3> low = {1e30f, 1e30f, 1e30f};
      std::array<float, 3> high = {-1e30f, -1e30f, -1e30f};
      for (const std::uint16_t vertex : vertices) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
          low[axis] = std::min(low[axis], mesh_.positions[std::size_t(vertex) * 3 + axis]);
          high[axis] = std::max(high[axis], mesh_.positions[std::size_t(vertex) * 3 + axis]);
        }
      }
      Bytes out;
      append(out, std::uint32_t(joint));
      append(out, low);
      append(out, high);
      append(out, std::uint32_t(vertices.size()));
      for (const std::uint16_t vertex : vertices) {
        append(out, vertex);
      }
      result.push_back(std::move(out));
    }
    return result;
  }

 private:
  const std::uint8_t* element(const Stream& stream, std::uint32_t vertex) const {
    return &bytes_[stream.data + vertex * stream.size];
  }

  std::size_t inner(std::uint32_t vertex) const {
    const std::size_t number =
        skin_.inner_map != 0 ? get<std::uint16_t>(bytes_, skin_.inner_map + vertex * 2) : vertex;
    return skin_.inner_data + number * kInnerSize;
  }

  static void put_index(Bytes& out, std::size_t at, std::size_t size, std::uint32_t index) {
    if (size == 2) {
      put(out, at, std::uint16_t(index));
    } else {
      put(out, at, index);
    }
  }

  void read_weights() {
    const Stream& stream = skin_.streams.at(kBoneMap);
    weights_.resize(stream.count);
    for (std::size_t vertex = 0; vertex < stream.count; ++vertex) {
      const std::size_t at = stream.data + vertex * stream.size;
      for (std::size_t k = 0; k < 4; ++k) {
        weights_[vertex].joints[k] = get<std::uint16_t>(bytes_, at + k * 2);
        weights_[vertex].weights[k] = float(bytes_[at + 8 + k]) / 255.0f;
      }
    }
  }

  refit::Influence weights_of(std::size_t vertex) const {
    const Source& source = mesh_.sources[vertex];
    if (untouched(source)) {
      return weights_[source.vertices[0]];
    }
    return mixed_influence(
        {weights_[source.vertices[0]], weights_[source.vertices[1]], weights_[source.vertices[2]]},
        source);
  }

  template <class T, std::size_t Count>
  std::array<float, Count> mixed(const Stream& stream, const Source& source) const {
    std::array<float, Count> sum{};
    for (std::size_t part = 0; part < 3; ++part) {
      std::array<T, Count> values;
      std::memcpy(values.data(), element(stream, source.vertices[part]), sizeof(values));
      for (std::size_t k = 0; k < Count; ++k) {
        sum[k] += float(values[k]) * source.shares[part];
      }
    }
    return sum;
  }

  void mix_element(Bytes& out, std::size_t at, const Stream& stream, std::size_t vertex) const {
    const Source& source = mesh_.sources[vertex];
    if (stream.type == kNormals) {
      auto normal = mixed<float, 3>(stream, source);
      normalize(normal, 0);
      put(out, at, normal);
    } else if (stream.type == kTexture) {
      put(out, at, mixed<float, 2>(stream, source));
    } else if (stream.type == kColours || stream.type == kMoreColours) {
      for (std::size_t k = 0; k < stream.size; ++k) {
        float sum = 0.0f;
        for (std::size_t part = 0; part < 3; ++part) {
          sum += float(element(stream, source.vertices[part])[k]) * source.shares[part];
        }
        out[at + k] = std::uint8_t(std::lround(std::clamp(sum, 0.0f, 255.0f)));
      }
      if (stream.type == kColours) {
        // A bit for each group, 0 in the ones the vertex belongs to. What lies in a triangle with
        // a hidden corner is hidden with it.
        std::uint8_t groups = 0xFF;
        for (std::size_t part = 0; part < 3; ++part) {
          if (source.shares[part] > 0.0f) {
            groups &= element(stream, source.vertices[part])[kHidingGroups];
          }
        }
        out[at + kHidingGroups] = groups;
      }
    } else if (stream.type == kTangents) {
      auto frame = mixed<std::int16_t, 8>(stream, source);
      normalize(frame, 0);
      normalize(frame, 4);
      for (const std::size_t k : {0, 1, 2, 4, 5, 6}) {
        put(out, at + k * 2,
            std::int16_t(std::lround(std::clamp(frame[k], -1.0f, 1.0f) * 32767.0f)));
      }
    } else if (stream.type == kBoneMap) {
      put_weights(out, at, weights_of(vertex));
    }
  }

  const Bytes& bytes_;
  const Skin& skin_;
  const CutMesh& mesh_;
  std::vector<refit::Influence> weights_;
};

// The shapes' chunk: their count, then for each a 48-byte head (all bits set + 0, name length with
// its closing zero + 4, vertex counts + 8 and + 12, the least move + 16 and the moves' extent + 28
// per axis, the count of vertex ranges + 40, the longest move + 44), the name, the ranges (first
// and past-the-last vertex, 16 bits each) and three bytes per vertex, 0 the least move and 255 the
// greatest.
bool parse_shapes(const Bytes& bytes, const Chunk& chunk, std::size_t vertices,
                  std::vector<ReadShape>& shapes) {
  const std::size_t end = chunk.offset + chunk.size;
  if (chunk.version != kMorphsVersion || chunk.size < 4) {
    return false;
  }
  const auto count = get<std::uint32_t>(bytes, chunk.offset);
  std::size_t at = chunk.offset + 4;
  for (std::uint32_t index = 0; index < count; ++index) {
    if (at + kMorphHead > end) {
      return false;
    }
    const std::size_t name_size = get<std::uint32_t>(bytes, at + 4);
    const std::size_t moved = get<std::uint32_t>(bytes, at + 12);
    const std::size_t ranges = get<std::uint32_t>(bytes, at + 40);
    const auto low = get<Vector3>(bytes, at + 16);
    const auto extent = get<Vector3>(bytes, at + 28);
    const std::size_t name_at = at + kMorphHead;
    if (name_size > 4096 || ranges > kMostVertices || moved > kMostVertices ||
        name_at + name_size + ranges * 4 + moved * 3 > end) {
      return false;
    }
    ReadShape shape;
    const char* name = reinterpret_cast<const char*>(bytes.data() + name_at);
    shape.name.assign(name, std::find(name, name + name_size, '\0'));
    const std::size_t ranges_at = name_at + name_size;
    for (std::size_t range = 0; range < ranges; ++range) {
      const auto first = get<std::uint16_t>(bytes, ranges_at + range * 4);
      const auto last = get<std::uint16_t>(bytes, ranges_at + range * 4 + 2);
      // Ranges that overlap could name far more vertices than there are.
      if (last > vertices || last < first ||
          std::size_t(last - first) > moved - shape.shape.vertices.size()) {
        return false;
      }
      for (std::uint32_t vertex = first; vertex < last; ++vertex) {
        shape.shape.vertices.push_back(vertex);
      }
    }
    if (shape.shape.vertices.size() != moved) {
      return false;
    }
    at = ranges_at + ranges * 4;
    for (std::size_t vertex = 0; vertex < moved; ++vertex, at += 3) {
      Vector3 move{};
      for (std::size_t axis = 0; axis < 3; ++axis) {
        move[axis] = low[axis] + extent[axis] * float(bytes[at + axis]) / 255.0f;
      }
      shape.shape.moves.push_back(move);
    }
    shapes.push_back(std::move(shape));
  }
  return at == end;
}

void append_shape(Bytes& out, const std::string& name, const Shape& shape) {
  Vector3 low = {0.0f, 0.0f, 0.0f};
  Vector3 high = {0.0f, 0.0f, 0.0f};
  float longest = 0.0f;
  for (const Vector3& move : shape.moves) {
    longest = std::max(longest, std::hypot(move[0], move[1], move[2]));
    for (std::size_t axis = 0; axis < 3; ++axis) {
      low[axis] = std::min(low[axis], move[axis]);
      high[axis] = std::max(high[axis], move[axis]);
    }
  }
  std::vector<std::pair<std::uint16_t, std::uint16_t>> ranges;
  for (const std::uint32_t vertex : shape.vertices) {
    if (!ranges.empty() && ranges.back().second == vertex) {
      ++ranges.back().second;
    } else {
      ranges.emplace_back(std::uint16_t(vertex), std::uint16_t(vertex + 1));
    }
  }
  const Vector3 extent = {high[0] - low[0], high[1] - low[1], high[2] - low[2]};
  append(out, kNoMesh);
  append(out, std::uint32_t(name.size() + 1));
  append(out, std::uint32_t(shape.vertices.size()));
  append(out, std::uint32_t(shape.vertices.size()));
  append(out, low);
  append(out, extent);
  append(out, std::uint32_t(ranges.size()));
  append(out, longest);
  out.insert(out.end(), name.begin(), name.end());
  out.push_back(0);
  for (const auto& range : ranges) {
    append(out, range.first);
    append(out, range.second);
  }
  for (const Vector3& move : shape.moves) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const float share = extent[axis] > 0.0f ? (move[axis] - low[axis]) / extent[axis] : 0.0f;
      out.push_back(std::uint8_t(std::lround(std::clamp(share, 0.0f, 1.0f) * 255.0f)));
    }
  }
}

// A shape of the uncut mesh on the cut one.
Shape carried(const Shape& shape, const CutMesh& mesh) {
  std::map<std::uint32_t, std::size_t> places;
  for (std::size_t index = 0; index < shape.vertices.size(); ++index) {
    places.emplace(shape.vertices[index], index);
  }
  Shape result;
  for (std::uint32_t vertex = 0; vertex < mesh.sources.size(); ++vertex) {
    const Source& source = mesh.sources[vertex];
    Vector3 move{};
    bool moves = false;
    for (std::size_t part = 0; part < 3; ++part) {
      const auto found = places.find(source.vertices[part]);
      if (source.shares[part] == 0.0f || found == places.end()) {
        continue;
      }
      moves = true;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        move[axis] += shape.moves[found->second][axis] * source.shares[part];
      }
    }
    if (moves) {
      result.vertices.push_back(vertex);
      result.moves.push_back(move);
    }
  }
  return result;
}

// The way the surface faces at each vertex with the mesh at `positions`. Vertices that lie together
// in `welds` (a seam of the texture) face one way.
std::vector<Vector3> facing(const std::vector<float>& welds, const std::vector<float>& positions,
                            const std::vector<std::uint32_t>& indices) {
  std::map<Vector3, Vector3> sums;
  for (std::size_t corner = 0; corner < indices.size(); corner += 3) {
    const Vector3 normal =
        across(place_at(positions, indices[corner]), place_at(positions, indices[corner + 1]),
               place_at(positions, indices[corner + 2]));
    for (std::size_t k = 0; k < 3; ++k) {
      Vector3& sum = sums[place_at(welds, indices[corner + k])];
      sum = moved(sum, normal, 1.0f);
    }
  }
  std::vector<Vector3> faces(welds.size() / 3);
  for (std::size_t vertex = 0; vertex < faces.size(); ++vertex) {
    faces[vertex] = sums[place_at(welds, vertex)];
    normalize(faces[vertex], 0);
  }
  return faces;
}

// Turns `way` as `from` turns to `to`, both of length one. Left as it is where they are opposite or
// one of them is nothing.
void turn(const Vector3& from, const Vector3& to, Vector3& way) {
  const float along = dot(from, to);
  if (along < -0.99f) {
    return;
  }
  const Vector3 axis = cross(from, to);
  const Vector3 once = cross(axis, way);
  const Vector3 twice = cross(axis, once);
  way = moved(moved(way, once, 1.0f), twice, 1.0f / (1.0f + along));
}

bool usable_mesh(const Skin& skin, const CutMesh& mesh) {
  if (mesh.sources.empty() || mesh.sources.size() > kMostVertices ||
      mesh.positions.size() != mesh.sources.size() * 3 ||
      mesh.triangle_sources.size() * 3 != mesh.indices.size()) {
    return false;
  }
  for (const Source& source : mesh.sources) {
    for (const std::uint32_t vertex : source.vertices) {
      if (vertex >= skin.vertices) {
        return false;
      }
    }
  }
  return std::all_of(mesh.indices.begin(), mesh.indices.end(),
                     [&](std::uint32_t index) { return index < mesh.sources.size(); }) &&
         std::is_sorted(mesh.triangle_sources.begin(), mesh.triangle_sources.end());
}

}  // namespace

refit::Influence mixed_influence(const std::array<refit::Influence, 3>& of, const Source& source) {
  std::map<std::uint16_t, float> sums;
  for (std::size_t part = 0; part < 3; ++part) {
    for (std::size_t k = 0; k < 4; ++k) {
      const float share = of[part].weights[k] * source.shares[part];
      if (share > 0.0f) {
        sums[of[part].joints[k]] += share;
      }
    }
  }
  std::vector<std::pair<std::uint16_t, float>> order(sums.begin(), sums.end());
  std::stable_sort(order.begin(), order.end(),
                   [](const auto& a, const auto& b) { return a.second > b.second; });
  order.resize(std::min<std::size_t>(order.size(), 4));
  float total = 0.0f;
  for (const auto& entry : order) {
    total += entry.second;
  }
  refit::Influence result;
  for (std::size_t k = 0; k < order.size(); ++k) {
    result.joints[k] = order[k].first;
    result.weights[k] = order[k].second / total;
  }
  return result;
}

Bytes chunk_file(const std::vector<FileChunk>& chunks) {
  if (chunks.size() > refit::kMostChunks) {
    return {};
  }
  Bytes out(kHeaderSize + chunks.size() * kEntrySize);
  std::memcpy(out.data(), "CrCh", 4);
  put(out, 4, kVersion);
  put(out, 8, std::uint32_t(chunks.size()));
  put(out, 12, std::uint32_t(kHeaderSize));
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    const FileChunk& chunk = chunks[index];
    const std::size_t entry = kHeaderSize + index * kEntrySize;
    put(out, entry, chunk.type);
    put(out, entry + 2, chunk.version);
    put(out, entry + 4, chunk.id);
    put(out, entry + 8, std::uint32_t(chunk.data.size()));
    put(out, entry + 12, std::uint32_t(out.size()));
    out.insert(out.end(), chunk.data.begin(), chunk.data.end());
    out.resize((out.size() + 3) & ~std::size_t(3));
  }
  return out;
}

bool read_look(const Bytes& bytes, SkinLook& look) {
  Skin skin;
  if (!read_skin(bytes, skin) || skin.streams.count(kTexture) == 0 ||
      skin.streams.count(kTangents) == 0) {
    return false;
  }
  look.vertices = skin.vertices;
  look.indices = skin.indices;
  look.texture = skin.streams[kTexture].data;
  look.tangents = skin.streams[kTangents].data;
  const auto colours = skin.streams.find(kColours);
  const bool readable = colours != skin.streams.end() && colours->second.size == 4;
  look.colours = readable ? colours->second.data : 0;
  look.subsets = std::move(skin.subsets);
  return true;
}

bool read_surface(const Bytes& bytes, SkinSurface& surface) {
  Skin skin;
  if (!read_skin(bytes, skin)) {
    return false;
  }
  const Stream& positions = skin.streams[kPositions];
  surface.positions.resize(positions.count * 3);
  std::memcpy(surface.positions.data(), &bytes[positions.data], positions.count * 12);
  surface.normals.clear();
  const auto normals = skin.streams.find(kNormals);
  if (normals != skin.streams.end()) {
    surface.normals.resize(normals->second.count * 3);
    std::memcpy(surface.normals.data(), &bytes[normals->second.data], normals->second.count * 12);
  }
  const auto usable = [](float value) { return std::fabs(value) <= kFarthest; };
  if (!std::all_of(surface.positions.begin(), surface.positions.end(), usable) ||
      !std::all_of(surface.normals.begin(), surface.normals.end(), usable)) {
    return false;
  }
  const Stream& indices = skin.streams[kIndices];
  surface.indices.resize(indices.count);
  for (std::size_t index = 0; index < indices.count; ++index) {
    const std::size_t at = indices.data + index * indices.size;
    surface.indices[index] =
        indices.size == 2 ? get<std::uint16_t>(bytes, at) : get<std::uint32_t>(bytes, at);
    if (surface.indices[index] >= skin.vertices) {
      return false;
    }
  }
  return true;
}

bool read_hiding_groups(const Bytes& bytes, Bytes& groups) {
  Skin skin;
  if (!read_skin(bytes, skin) || skin.streams.count(kColours) == 0) {
    return false;
  }
  const Stream& colours = skin.streams[kColours];
  groups.resize(colours.count);
  for (std::size_t vertex = 0; vertex < groups.size(); ++vertex) {
    groups[vertex] = bytes[colours.data + vertex * colours.size + kHidingGroups];
  }
  return true;
}

Bytes with_hiding_groups(const Bytes& bytes, const Bytes& groups) {
  Bytes before;
  Skin skin;
  if (!read_hiding_groups(bytes, before) || before.size() != groups.size() ||
      !read_skin(bytes, skin)) {
    return {};
  }
  const Stream& colours = skin.streams[kColours];
  Bytes out = bytes;
  for (std::size_t vertex = 0; vertex < groups.size(); ++vertex) {
    out[colours.data + vertex * colours.size + kHidingGroups] = groups[vertex];
  }
  return out;
}

Bytes placed_skin(const Bytes& bytes, const std::vector<float>& positions) {
  Skin skin;
  SkinSurface surface;
  if (!read_skin(bytes, skin) || !read_surface(bytes, surface) ||
      positions.size() != surface.positions.size()) {
    return {};
  }
  const std::vector<Vector3> before = facing(surface.positions, surface.positions, surface.indices);
  const std::vector<Vector3> after = facing(surface.positions, positions, surface.indices);
  Bytes out = bytes;
  std::memcpy(&out[skin.streams[kPositions].data], positions.data(), positions.size() * 4);
  const auto normals = skin.streams.find(kNormals);
  const auto tangents = skin.streams.find(kTangents);
  for (std::size_t vertex = 0; vertex < skin.vertices; ++vertex) {
    if (normals != skin.streams.end()) {
      const std::size_t at = normals->second.data + vertex * normals->second.size;
      auto normal = get<Vector3>(bytes, at);
      turn(before[vertex], after[vertex], normal);
      put(out, at, normal);
    }
    if (tangents == skin.streams.end()) {
      continue;
    }
    // The tangent and the bitangent, each followed by its handedness.
    for (const std::size_t first : {0, 4}) {
      const std::size_t at = tangents->second.data + vertex * tangents->second.size + first * 2;
      const auto packed = get<std::array<std::int16_t, 3>>(bytes, at);
      Vector3 way = {float(packed[0]), float(packed[1]), float(packed[2])};
      turn(before[vertex], after[vertex], way);
      for (std::size_t k = 0; k < 3; ++k) {
        put(out, at + k * 2, std::int16_t(std::lround(std::clamp(way[k], -32767.0f, 32767.0f))));
      }
    }
  }
  return out;
}

Bytes rewrite_skin(const Bytes& bytes, const CutMesh& mesh, const std::vector<NamedShape>& shapes) {
  Skin skin;
  if (!read_skin(bytes, skin) || !usable_mesh(skin, mesh)) {
    return {};
  }
  const Writer writer(bytes, skin, mesh);
  std::vector<ReadShape> own_shapes;
  std::vector<FileChunk> chunks;
  std::int32_t next_id = 1;
  bool wrote_bones = false;
  bool wrote_shapes = false;
  for (const Chunk& chunk : skin.chunks) {
    if (chunk.id > kMostChunkId) {
      return {};
    }
    next_id = std::max(next_id, chunk.id + 1);
  }
  const auto shape_data = [&]() {
    Bytes data;
    append(data, std::uint32_t(own_shapes.size() + shapes.size()));
    for (const NamedShape& shape : shapes) {
      append_shape(data, shape.name, *shape.shape);
    }
    for (const ReadShape& own : own_shapes) {
      append_shape(data, own.name, carried(own.shape, mesh));
    }
    return data;
  };
  for (const Chunk& chunk : skin.chunks) {
    FileChunk written{chunk.type, chunk.version, chunk.id, {}};
    if (chunk.type == kStream) {
      written.data = writer.stream(chunk);
    } else if (chunk.type == kSubsets) {
      written.data = writer.subsets(chunk);
    } else if (chunk.type == kMesh) {
      written.data = writer.mesh(chunk);
    } else if (chunk.type == kInnerVertices) {
      written.data = writer.inner_vertices(chunk);
    } else if (chunk.type == kInnerMap) {
      written.data = writer.inner_map();
    } else if (chunk.type == kInnerFaces) {
      written.data = writer.inner_faces();
    } else if (chunk.type == kBoneMeshes) {
      if (!wrote_bones) {
        wrote_bones = true;
        for (Bytes& data : writer.bone_meshes()) {
          chunks.push_back({chunk.type, chunk.version, next_id++, std::move(data)});
        }
      }
      continue;
    } else if (chunk.type == kMorphs) {
      if (wrote_shapes || !parse_shapes(bytes, chunk, skin.vertices, own_shapes)) {
        return {};
      }
      wrote_shapes = true;
      written.data = shape_data();
    } else {
      written.data.assign(bytes.begin() + std::ptrdiff_t(chunk.offset),
                          bytes.begin() + std::ptrdiff_t(chunk.offset + chunk.size));
    }
    chunks.push_back(std::move(written));
  }
  if (!wrote_shapes && !shapes.empty()) {
    chunks.push_back({kMorphs, kMorphsVersion, next_id++, shape_data()});
  }
  return chunk_file(chunks);
}

CutMesh uncut_mesh(const SkinSurface& surface) {
  CutMesh mesh;
  const std::size_t vertices = surface.positions.size() / 3;
  mesh.positions = surface.positions;
  mesh.indices = surface.indices;
  mesh.triangle_sources.resize(surface.indices.size() / 3);
  std::iota(mesh.triangle_sources.begin(), mesh.triangle_sources.end(), 0u);
  mesh.cut_off.assign(mesh.triangle_sources.size(), 0);
  mesh.sides.assign(vertices, 0);
  mesh.sources.resize(vertices);
  for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
    mesh.sources[vertex].vertices = {std::uint32_t(vertex), 0, 0};
  }
  return mesh;
}

Bytes settled_skin(const Bytes& bytes, const CutMesh& mesh, const std::vector<float>& positions) {
  if (positions.size() != mesh.positions.size()) {
    return {};
  }
  CutMesh left;
  left.sources = mesh.sources;
  left.positions = positions;
  for (std::size_t triangle = 0; triangle < mesh.triangle_sources.size(); ++triangle) {
    if (mesh.cut_off[triangle]) {
      continue;
    }
    const auto first = mesh.indices.begin() + std::ptrdiff_t(triangle * 3);
    left.indices.insert(left.indices.end(), first, first + 3);
    left.triangle_sources.push_back(mesh.triangle_sources[triangle]);
  }
  return left.indices.empty() ? Bytes{} : rewrite_skin(bytes, left, {});
}

namespace {

Vector3 turned(const std::array<Vector3, 3>& rotation, const Vector3& way) {
  return {dot(rotation[0], way), dot(rotation[1], way), dot(rotation[2], way)};
}

// Turns the normals and tangents of a skin.
void turn_look(Bytes& bytes, const Skin& skin, const std::array<Vector3, 3>& rotation) {
  if (const auto normals = skin.streams.find(kNormals); normals != skin.streams.end()) {
    for (std::size_t vertex = 0; vertex < skin.vertices; ++vertex) {
      const std::size_t at = normals->second.data + vertex * normals->second.size;
      put(bytes, at, turned(rotation, get<Vector3>(bytes, at)));
    }
  }
  if (const auto tangents = skin.streams.find(kTangents); tangents != skin.streams.end()) {
    for (std::size_t vertex = 0; vertex < skin.vertices; ++vertex) {
      // The tangent and the bitangent, each followed by its handedness.
      for (const std::size_t first : {0, 4}) {
        const std::size_t at = tangents->second.data + vertex * tangents->second.size + first * 2;
        const auto packed = get<std::array<std::int16_t, 3>>(bytes, at);
        const Vector3 way =
            turned(rotation, {float(packed[0]), float(packed[1]), float(packed[2])});
        for (std::size_t k = 0; k < 3; ++k) {
          put(bytes, at + k * 2,
              std::int16_t(std::lround(std::clamp(way[k], -32767.0f, 32767.0f))));
        }
      }
    }
  }
}

}  // namespace

Bytes skin_held_by(const Bytes& bytes, const std::array<Vector3, 3>& rotation, const Bytes& on,
                   const std::vector<refit::Influence>& influences) {
  // The groups the game hides a vertex with, but for the first person's.
  constexpr std::uint8_t kInNoGroup = 0xFE;
  Skin skin;
  refit::SkinFile holder;
  std::vector<Chunk> skeleton;
  if (!read_skin(bytes, skin) || influences.size() != skin.vertices ||
      !refit::read_skin(on, holder) || !refit::read_chunks(on, skeleton) ||
      (skin.inner_data != 0 && skin.inner_vertices != skin.vertices)) {
    return {};
  }
  for (const refit::Influence& influence : influences) {
    for (std::size_t k = 0; k < 4; ++k) {
      if (influence.weights[k] > 0.0f && influence.joints[k] >= holder.joints.size()) {
        return {};
      }
    }
  }
  Bytes held = bytes;
  const Stream& bone_map = skin.streams[kBoneMap];
  for (std::size_t vertex = 0; vertex < skin.vertices; ++vertex) {
    put_weights(held, bone_map.data + vertex * bone_map.size, influences[vertex]);
    if (skin.inner_data != 0) {
      const std::size_t number =
          skin.inner_map != 0 ? get<std::uint16_t>(bytes, skin.inner_map + vertex * 2) : vertex;
      const std::size_t at = skin.inner_data + number * kInnerSize;
      std::memcpy(&held[at + kInnerJoints], influences[vertex].joints.data(), 8);
      std::memcpy(&held[at + kInnerWeights], influences[vertex].weights.data(), 16);
    }
  }
  if (const auto colours = skin.streams.find(kColours); colours != skin.streams.end()) {
    for (std::size_t vertex = 0; vertex < skin.vertices; ++vertex) {
      held[colours->second.data + vertex * colours->second.size + kHidingGroups] |= kInNoGroup;
    }
  }
  turn_look(held, skin, rotation);
  std::vector<FileChunk> chunks;
  for (const Chunk& chunk : skin.chunks) {
    const Bytes* source = &held;
    Chunk part = chunk;
    if (chunk.type == kBones || chunk.type == kPhysicalBones || chunk.type == kPhysicalShapes) {
      const auto same = std::find_if(skeleton.begin(), skeleton.end(),
                                     [&](const Chunk& other) { return other.type == chunk.type; });
      if (same == skeleton.end()) {
        // What it says of the joints before means nothing for these.
        continue;
      }
      source = &on;
      part = *same;
    }
    const auto first = source->begin() + std::ptrdiff_t(part.offset);
    chunks.push_back(
        {part.type, part.version, chunk.id, Bytes(first, first + std::ptrdiff_t(part.size))});
  }
  const Bytes joined = chunk_file(chunks);
  // Written once more for the boxes of the joints, which the vertices are in now.
  Skin whole;
  SkinSurface surface;
  if (!read_skin(joined, whole) || !read_surface(joined, surface)) {
    return {};
  }
  return rewrite_skin(joined, uncut_mesh(surface), {});
}

bool read_shapes(const Bytes& bytes, std::vector<ReadShape>& shapes) {
  Skin skin;
  if (!read_skin(bytes, skin)) {
    return false;
  }
  for (const Chunk& chunk : skin.chunks) {
    if (chunk.type == kMorphs && !parse_shapes(bytes, chunk, skin.vertices, shapes)) {
      return false;
    }
  }
  return true;
}

}  // namespace kcds::runtime::appearance::cut
