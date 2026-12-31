#include "over_body.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <utility>

#include "../cut/cloth_surface.hpp"

namespace kcds::runtime::appearance::shape {
namespace {

using cut::ClothSurface;

// Cloth from this far inside the body to this far over it covers a place, metres.
constexpr float kInside = 0.01f;
constexpr float kCovers = 0.04f;
// Looser cloth may come this near.
constexpr float kNearest = 0.004f;
// Moves shorter than this are not seen.
constexpr float kSmallest = 0.0003f;
// Cloth over a place faces the way the body does there, at least by this much: the sleeve beside
// the trunk and the other leg of the trousers do not.
constexpr float kFaces = 0.3f;
// A skin that ends in a seam to another one stays within this of it, metres.
constexpr float kMostAtRim = 0.002f;
// Farther than this no cloth is moved out: it is not the triangles that lag there.
constexpr float kMostOut = 0.025f;
// Corners are moved out along the ways of several places, which can leave a little to do.
constexpr int kRounds = 8;

// The first of the vertices that lie in one place: at a seam of the texture there are several, and
// they have to stay together.
std::vector<std::uint32_t> firsts_of(const std::vector<float>& positions) {
  std::vector<std::uint32_t> firsts(positions.size() / 3);
  std::map<Vector3, std::uint32_t> known;
  for (std::uint32_t vertex = 0; vertex < firsts.size(); ++vertex) {
    firsts[vertex] = known.try_emplace(place_at(positions, vertex), vertex).first->second;
  }
  return firsts;
}

// The vertices, by the first in their place, on an edge that only one triangle has.
std::vector<std::uint8_t> on_rim(const std::vector<std::uint32_t>& indices,
                                 const std::vector<std::uint32_t>& firsts) {
  std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
  for (std::size_t index = 0; index < indices.size(); ++index) {
    const std::size_t next = index % 3 == 2 ? index - 2 : index + 1;
    const auto [low, high] = std::minmax({firsts[indices[index]], firsts[indices[next]]});
    ++edges[{low, high}];
  }
  std::vector<std::uint8_t> rim(firsts.size(), 0);
  for (const auto& [edge, triangles] : edges) {
    if (triangles == 1) {
      rim[edge.first] = rim[edge.second] = 1;
    }
  }
  return rim;
}

// The clothes, and what is worked out of them once for all parts.
struct Cloth {
  const cut::SkinSurface& skin;
  ClothSurface surface;
  std::vector<std::uint32_t> firsts;
  std::vector<std::uint8_t> rim;
};

// The body with a whole part.
struct Grown {
  std::vector<float> positions;
  // Of the length its triangles give them.
  std::vector<Vector3> normals;
};

Grown grown_by(const cut::SkinSurface& body, const std::vector<std::uint32_t>& firsts,
               const std::vector<Vector3>& moves) {
  Grown grown{body.positions, std::vector<Vector3>(moves.size(), Vector3{})};
  for (std::size_t vertex = 0; vertex < moves.size(); ++vertex) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      grown.positions[vertex * 3 + axis] += moves[vertex][axis];
    }
  }
  for (std::size_t first = 0; first + 2 < body.indices.size(); first += 3) {
    const std::uint32_t* corners = &body.indices[first];
    const Vector3 facing =
        across(place_at(grown.positions, corners[0]), place_at(grown.positions, corners[1]),
               place_at(grown.positions, corners[2]));
    for (int corner = 0; corner < 3; ++corner) {
      Vector3& normal = grown.normals[firsts[corners[corner]]];
      normal = moved(normal, facing, 1.0f);
    }
  }
  return grown;
}

// A place of the body under the cloth: where it lies once the whole part shows, which way it faces
// then, what lies over it, and how far over it that has to stay.
struct Covered {
  Vector3 place{};
  Vector3 normal{};
  std::array<std::uint32_t, 3> corners{};
  std::array<float, 3> shares{};
  float keep = 0.0f;
};

// Of the triangle's three corners in the place.
std::array<float, 3> shares_of(const ClothSurface::Crossing& at) {
  return {1.0f - at.second_share - at.third_share, at.second_share, at.third_share};
}

std::vector<Covered> covered_places(const cut::SkinSurface& body,
                                    const std::vector<std::uint32_t>& body_firsts,
                                    const std::vector<Vector3>& moves, const Cloth& cloth) {
  const Grown grown = grown_by(body, body_firsts, moves);
  std::vector<Covered> covered;
  for (std::uint32_t vertex = 0; vertex < moves.size(); ++vertex) {
    if (length_of(moves[vertex]) < kSmallest) {
      continue;
    }
    const Vector3 rests = place_at(body.normals, vertex);
    const auto faces = [&](const ClothSurface::Crossing& crossing) {
      const auto corners = cloth.surface.corners(crossing);
      const auto shares = shares_of(crossing);
      Vector3 way{};
      for (std::size_t corner = 0; corner < 3; ++corner) {
        way = moved(way, place_at(cloth.skin.normals, corners[corner]), shares[corner]);
      }
      return dot(way, rests) >= kFaces;
    };
    const auto over =
        cloth.surface.nearest(place_at(body.positions, vertex), rests, -kInside, kCovers, faces);
    const Vector3& turned = grown.normals[body_firsts[vertex]];
    const float length = length_of(turned);
    if (!over || length <= 0.0f) {
      continue;
    }
    Covered one;
    one.corners = cloth.surface.corners(*over);
    one.shares = shares_of(*over);
    // Whichever way round the file's triangles are.
    one.normal = moved({}, turned, (dot(turned, rests) < 0.0f ? -1.0f : 1.0f) / length);
    one.place = place_at(grown.positions, vertex);
    one.keep = std::min(over->distance, kNearest);
    covered.push_back(one);
  }
  return covered;
}

// Moves the cloth out once wherever the whole part brings the body too near. False when it does so
// nowhere.
bool move_out(const std::vector<Covered>& covered, const Cloth& cloth, std::vector<Vector3>& moves,
              std::vector<Vector3>& further) {
  std::vector<Vector3> now(moves.size(), Vector3{});
  bool any = false;
  for (const Covered& one : covered) {
    Vector3 over{};
    for (std::size_t corner = 0; corner < 3; ++corner) {
      const std::uint32_t vertex = one.corners[corner];
      const Vector3 place =
          moved(moved(place_at(cloth.skin.positions, vertex), moves[vertex], 1.0f),
                further[cloth.firsts[vertex]], 1.0f);
      over = moved(over, place, one.shares[corner]);
    }
    const float by = one.keep - dot(minus(over, one.place), one.normal);
    if (by < kSmallest) {
      continue;
    }
    any = true;
    for (const std::uint32_t corner : one.corners) {
      Vector3& way = now[cloth.firsts[corner]];
      if (length_of(way) < by) {
        way = moved({}, one.normal, by);
      }
    }
  }
  for (std::size_t vertex = 0; vertex < now.size() && any; ++vertex) {
    further[vertex] = moved(further[vertex], now[vertex], 1.0f);
    const float length = length_of(further[vertex]);
    const float most = cloth.rim[vertex] ? kMostAtRim : kMostOut;
    if (length > most) {
      further[vertex] = moved({}, further[vertex], most / length);
    }
  }
  return any;
}

}  // namespace

void keep_over_body(const cut::SkinSurface& body, const std::vector<PartMoves>& body_parts,
                    const cut::SkinSurface& cloth, std::vector<PartMoves>& cloth_parts) {
  if (body.normals.size() != body.positions.size() ||
      cloth.normals.size() != cloth.positions.size()) {
    return;
  }
  const std::vector<std::uint32_t> body_firsts = firsts_of(body.positions);
  std::vector<std::uint32_t> firsts = firsts_of(cloth.positions);
  std::vector<std::uint8_t> rim = on_rim(cloth.indices, firsts);
  const Cloth over{cloth, ClothSurface(cloth.positions, cloth.indices), std::move(firsts),
                   std::move(rim)};
  for (PartMoves& part : cloth_parts) {
    const auto same = std::find_if(body_parts.begin(), body_parts.end(),
                                   [&](const auto& other) { return other.shape == part.shape; });
    if (same == body_parts.end() || same->moves.size() != body_firsts.size() ||
        part.moves.size() != over.firsts.size() || part.gives.size() != part.moves.size()) {
      continue;
    }
    const std::vector<Covered> covered = covered_places(body, body_firsts, same->moves, over);
    std::vector<Vector3> further(part.moves.size(), Vector3{});
    for (int round = 0; round < kRounds; ++round) {
      if (!move_out(covered, over, part.moves, further)) {
        break;
      }
    }
    // At a seam the vertex that gives least counts, or it would open.
    std::vector<float> gives(part.moves.size(), 1.0f);
    for (std::size_t vertex = 0; vertex < gives.size(); ++vertex) {
      float& least = gives[over.firsts[vertex]];
      least = std::min(least, part.gives[vertex]);
    }
    for (std::size_t vertex = 0; vertex < part.moves.size(); ++vertex) {
      const std::uint32_t first = over.firsts[vertex];
      part.moves[vertex] = moved(part.moves[vertex], further[first], gives[first]);
    }
  }
}

}  // namespace kcds::runtime::appearance::shape
