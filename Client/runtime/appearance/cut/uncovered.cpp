#include "uncovered.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "skin_rewrite.hpp"

namespace kcds::runtime::appearance::cut {
namespace {

// One looks in under a hem, where the cloth hangs at least so loose that nothing sticks out.
// Farther in than kUnderHem it has to hang looser, by this share of the way beyond: the inside of
// the legs shows all the way up, what lies close under the cloth does not.
constexpr float kUnderHem = 0.12f;
constexpr float kLoose = 0.02f;
constexpr float kLooserFarther = 0.1f;
// Through the gap of a cut one looks in from the side, the farther under the cloth the deeper the
// body lies below it, and this much more to where a whole triangle of the body shows.
constexpr float kFromSide = 0.02f;
// Farther from the piece than this nothing was covered by it.
constexpr float kReach = 0.45f;
constexpr float kFar = 1e6f;
// Clothes this near to a place cover it. Those without a cut do so only straight above it, also
// when they lie a little inside the body they hide.
constexpr float kCovers = 0.04f;
constexpr float kInside = 0.01f;
// Cloth nearer than this to a place that shows gets it moved in, up to kMostTuck: a simulated
// skirt hangs nearer to the legs than it does at rest. It begins just below the hem and is whole
// just above it (kTuckRange), so the legs have no step there.
constexpr float kClear = 0.05f;
constexpr float kMostTuck = 0.03f;
constexpr float kTuckRange = 0.02f;
// A part of the body that the clothes replaced ends in the cloth this far from a cut, where nobody
// sees it end, and is moved in by no more than this: an arm is not much thicker.
constexpr float kPartUnderCut = 0.08f;
constexpr float kMostPartTuck = 0.012f;
// The first bit is the group first person hides, whatever is worn.
constexpr std::uint8_t kGroups = 0xFE;

float squared_distance(const Vector3& a, const Vector3& b) {
  const Vector3 way = minus(a, b);
  return dot(way, way);
}

// Whether a vertex is in a group clothes hide.
bool in_group(std::uint8_t groups) {
  return (groups & kGroups) != kGroups;
}

// Whether the place lies just under the piece and nearer than `far` to the cut.
bool near_cut(const Uncovered& cut, const Vector3& place, float far) {
  return std::min(cut.fallen.distance(place, kCovers), cut.kept.distance(place, kCovers)) <
             kCovers &&
         std::any_of(
             cut.edge.begin(), cut.edge.end(),
             [&](const Vector3& edge) { return squared_distance(edge, place) < far * far; });
}

// How far over the place the nearest clothes without a cut lie, nothing when none cover it.
std::optional<float> clothes_over(const WornOver& over, const Vector3& place,
                                  const Vector3& normal) {
  std::optional<float> nearest;
  for (const auto& cloth : over.clothes) {
    const std::optional<float> far = cloth->surface.over(place, normal, -kInside, kCovers);
    if (far && (!nearest || *far < *nearest)) {
      nearest = far;
    }
  }
  return nearest;
}

// What `cut` leaves over the place asks for.
float tucked_under(const Uncovered& cut, const Vector3& place) {
  const float kept = cut.kept.distance(place, kClear);
  if (kept >= kClear) {
    return 0.0f;
  }
  float hem = kTuckRange * kTuckRange;
  for (const Vector3& edge : cut.edge) {
    hem = std::min(hem, squared_distance(edge, place));
  }
  hem = std::sqrt(hem);
  const bool fell = !cut.hangs && cut.fallen.distance(place, kClear) < kept;
  const float share = 0.5f + (fell ? -0.5f : 0.5f) * hem / kTuckRange;
  return std::min(kClear - kept, kMostTuck) * share * share * (3.0f - 2.0f * share);
}

// Whether the piece lies round the place: on both sides of it, along the body's width, its depth or
// its height. Above the waist of a skirt nothing was ever under it.
bool is_inside(const ClothSurface& piece, const Vector3& place) {
  for (std::size_t axis = 0; axis < 3; ++axis) {
    Vector3 way{};
    way[axis] = 1.0f;
    if (piece.over(place, way, 0.0f, kReach) && piece.over(place, way, -kReach, 0.0f)) {
      return true;
    }
  }
  return false;
}

}  // namespace

Uncovered uncovered_by(const CutMesh& mesh, const std::vector<float>& opened) {
  const std::size_t vertices = mesh.positions.size() / 3;
  std::vector<std::uint8_t> falls(vertices, 0);
  std::vector<std::uint8_t> stays(vertices, 0);
  for (std::size_t index = 0; index < mesh.indices.size(); ++index) {
    (mesh.cut_off[index / 3] ? falls : stays)[mesh.indices[index]] = 1;
  }
  Uncovered cut;
  std::vector<Vector3> fallen;
  std::vector<Vector3> kept;
  for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
    const Vector3 place = place_at(mesh.positions, vertex);
    if (falls[vertex]) {
      fallen.push_back(place);
    }
    if (stays[vertex]) {
      kept.push_back(place);
    }
    if (mesh.sides[vertex] != 0) {
      cut.edge.push_back(place);
      cut.opened.push_back(std::sqrt(squared_distance(place, place_at(opened, vertex))));
    }
  }
  cut.fallen = fallen;
  cut.kept = kept;
  cut.piece = std::make_shared<const ClothSurface>(mesh.positions, mesh.indices);
  return cut;
}

bool bares(const Uncovered& cut, const Vector3& place) {
  const float fallen = cut.fallen.distance(place, kReach);
  const float kept = cut.kept.distance(place, kReach);
  if (std::min(fallen, kept) >= kReach) {
    return false;
  }
  if (fallen < kept && (!cut.hangs || fallen >= kLoose)) {
    return fallen < kCovers || is_inside(*cut.piece, place);
  }
  // How far the cloth that still hangs is away.
  const float loose = cut.hangs ? std::min(fallen, kept) : kept;
  const float under_hem = kUnderHem + (loose - kLoose) / kLooserFarther;
  float hem = kFar;
  for (std::size_t vertex = 0; vertex < cut.edge.size(); ++vertex) {
    const float far = squared_distance(cut.edge[vertex], place);
    const float reach = cut.opened[vertex] + loose + kFromSide;
    if (far < reach * reach) {
      return loose < kCovers || is_inside(*cut.piece, place);
    }
    hem = std::min(hem, far);
  }
  return loose >= kLoose && hem < under_hem * under_hem && is_inside(*cut.piece, place);
}

bool is_bared(const WornOver& over, const Vector3& place, const Vector3& normal, float under_cut) {
  std::map<std::string, bool> pieces;
  for (const auto& cut : over.cuts) {
    if (bares(*cut, place) || near_cut(*cut, place, under_cut)) {
      pieces[cut->model] = true;
    } else if (std::min(cut->fallen.distance(place, kCovers), cut->kept.distance(place, kCovers)) <
               kCovers) {
      pieces.try_emplace(cut->model, false);
    }
  }
  return !pieces.empty() &&
         std::all_of(pieces.begin(), pieces.end(), [](const auto& one) { return one.second; }) &&
         !clothes_over(over, place, normal);
}

float tucked(const WornOver& over, const Vector3& place, const Vector3& normal) {
  // Where one cut of a piece took the cloth away, another has nothing left there.
  std::map<std::string, float> pieces;
  for (const auto& cut : over.cuts) {
    const float move = tucked_under(*cut, place);
    const auto [piece, first] = pieces.try_emplace(cut->model, move);
    if (!first) {
      piece->second = std::min(piece->second, move);
    }
  }
  const std::optional<float> clothes = clothes_over(over, place, normal);
  float most = clothes ? std::min(kClear - *clothes, kMostTuck) : 0.0f;
  for (const auto& piece : pieces) {
    most = std::max(most, piece.second);
  }
  return most;
}

ClothSurface surface_of(const std::vector<std::uint8_t>& bytes, const std::vector<float>* places) {
  SkinSurface surface;
  if (!read_surface(bytes, surface)) {
    return {};
  }
  if (places && places->size() == surface.positions.size()) {
    surface.positions = *places;
  }
  return {std::move(surface.positions), std::move(surface.indices)};
}

namespace {

// A skin and the vertices of it that are bared.
struct Bared {
  SkinSurface surface;
  std::vector<std::uint8_t> groups;
  std::vector<std::uint8_t> shown;
};

// What tells the two kinds of skins apart.
struct Rules {
  // Whether what is worn hides a vertex with these groups.
  bool (*hidden)(std::uint8_t groups);
  // is_bared's `under_cut`, and the farthest a vertex is moved in.
  float under_cut;
  float most_tuck;
};
constexpr Rules kWornSkin = {in_group, 0.0f, kMostTuck};
constexpr Rules kReplacedPart = {[](std::uint8_t) { return true; }, kPartUnderCut, kMostPartTuck};

// Nothing when it is no skin or none of it is bared.
std::optional<Bared> bared_of(const std::vector<std::uint8_t>& bytes, const WornOver& over,
                              const Rules& rules) {
  Bared bared;
  SkinSurface& surface = bared.surface;
  std::vector<std::uint8_t>& shown = bared.shown;
  if (!read_surface(bytes, surface) || !read_hiding_groups(bytes, bared.groups)) {
    return std::nullopt;
  }
  // Without normals nothing is moved in and other clothes cover nothing.
  if (surface.normals.size() != surface.positions.size()) {
    surface.normals.assign(surface.positions.size(), 0.0f);
  }
  shown.assign(bared.groups.size(), 0);
  for (std::size_t vertex = 0; vertex < shown.size(); ++vertex) {
    shown[vertex] = rules.hidden(bared.groups[vertex]) &&
                    is_bared(over, place_at(surface.positions, vertex),
                             place_at(surface.normals, vertex), rules.under_cut);
  }
  // A triangle is not drawn when one of its corners is hidden, so at the border all are shown.
  const std::vector<std::uint8_t> inside = shown;
  for (std::size_t first = 0; first + 2 < surface.indices.size(); first += 3) {
    const std::uint32_t* corners = &surface.indices[first];
    if (inside[corners[0]] || inside[corners[1]] || inside[corners[2]]) {
      shown[corners[0]] = shown[corners[1]] = shown[corners[2]] = 1;
    }
  }
  bool changed = false;
  for (std::size_t vertex = 0; vertex < shown.size(); ++vertex) {
    shown[vertex] = shown[vertex] && rules.hidden(bared.groups[vertex]);
    changed = changed || shown[vertex];
  }
  return changed ? std::optional(std::move(bared)) : std::nullopt;
}

// The skin with those vertices out of every group and tucked in under the cloth.
std::vector<std::uint8_t> opened_skin(const std::vector<std::uint8_t>& bytes, const WornOver& over,
                                      const Bared& bared, const Rules& rules) {
  const SkinSurface& surface = bared.surface;
  std::vector<std::uint8_t> groups = bared.groups;
  std::vector<float> positions = surface.positions;
  for (std::size_t vertex = 0; vertex < groups.size(); ++vertex) {
    if (!bared.shown[vertex]) {
      continue;
    }
    groups[vertex] |= kGroups;
    const Vector3 normal = place_at(surface.normals, vertex);
    // By its share, so that it narrows evenly from the cut on.
    const float move =
        tucked(over, place_at(surface.positions, vertex), normal) * (rules.most_tuck / kMostTuck);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      positions[vertex * 3 + axis] -= normal[axis] * move;
    }
  }
  const std::vector<std::uint8_t> tucked_in = placed_skin(bytes, positions);
  return with_hiding_groups(tucked_in.empty() ? bytes : tucked_in, groups);
}

}  // namespace

std::vector<std::uint8_t> bared_skin(const std::vector<std::uint8_t>& bytes, const WornOver& over) {
  const std::optional<Bared> bared = bared_of(bytes, over, kWornSkin);
  return bared ? opened_skin(bytes, over, *bared, kWornSkin) : std::vector<std::uint8_t>();
}

std::vector<std::uint8_t> bared_part(const std::vector<std::uint8_t>& bytes, const WornOver& over) {
  const std::optional<Bared> bared = bared_of(bytes, over, kReplacedPart);
  if (!bared) {
    return {};
  }
  const std::vector<std::uint8_t> opened = opened_skin(bytes, over, *bared, kReplacedPart);
  SkinSurface surface;
  if (!read_surface(opened, surface)) {
    return {};
  }
  CutMesh mesh = uncut_mesh(surface);
  for (std::size_t triangle = 0; triangle < mesh.cut_off.size(); ++triangle) {
    const std::uint32_t* corners = &mesh.indices[triangle * 3];
    mesh.cut_off[triangle] =
        !bared->shown[corners[0]] || !bared->shown[corners[1]] || !bared->shown[corners[2]];
  }
  return settled_skin(opened, mesh, mesh.positions);
}

}  // namespace kcds::runtime::appearance::cut
