#include "cut_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "../groups.hpp"

namespace kcds::runtime::appearance::cut {
namespace {

// A vertex this near to the line (metres) counts as lying on it.
constexpr double kOnLine = 5e-5;
// A point of the line this near to a vertex or an edge takes the place on it. Well under kOnLine,
// so that place still counts as on the line.
constexpr double kAtVertex = 2e-5;
constexpr std::size_t kMostPoints = 512;
constexpr std::size_t kMostVertices = 65535;
constexpr std::size_t kMostTriangles = 262144;
constexpr float kMostDepth = 1.0f;
constexpr float kBeside = 1e-4f;

struct Triangle {
  std::array<std::uint32_t, 3> corners{};
  std::uint32_t source = 0;
  bool alive = true;
};

struct Flat {
  double x = 0.0;
  double y = 0.0;
  double height = 0.0;
};

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  if (a > b) {
    std::swap(a, b);
  }
  return (std::uint64_t(a) << 32) | b;
}

struct PositionHash {
  std::size_t operator()(const std::array<std::uint32_t, 3>& bits) const {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const std::uint32_t part : bits) {
      hash = (hash ^ part) * 1099511628211ULL;
      hash ^= hash >> 29;
    }
    return std::size_t(hash);
  }
};

class Cutter {
 public:
  Cutter(const std::vector<float>& positions, const std::vector<std::uint32_t>& indices,
         const CutLine& line, CutMesh& mesh)
      : line_(line), mesh_(mesh) {
    const std::size_t vertex_count = positions.size() / 3;
    mesh_ = CutMesh{};
    mesh_.positions = positions;
    mesh_.sources.resize(vertex_count);
    flat_.resize(vertex_count);
    for (std::size_t vertex = 0; vertex < vertex_count; ++vertex) {
      mesh_.sources[vertex].vertices = {std::uint32_t(vertex), std::uint32_t(vertex),
                                        std::uint32_t(vertex)};
      flat_[vertex] = flatten(&positions[vertex * 3]);
    }
    find_places();
    triangles_.resize(indices.size() / 3);
    for (std::size_t triangle = 0; triangle < triangles_.size(); ++triangle) {
      triangles_[triangle].corners = {indices[triangle * 3], indices[triangle * 3 + 1],
                                      indices[triangle * 3 + 2]};
      triangles_[triangle].source = std::uint32_t(triangle);
    }
    choose_near();
  }

  bool run() {
    if (near_.empty() || over_limit()) {
      return false;
    }
    for (const Point2& point : line_.points) {
      insert_point(point);
      if (over_limit()) {
        return false;
      }
    }
    const std::size_t segments = segment_count();
    for (std::size_t segment = 0; segment < segments; ++segment) {
      cut_segment(segment);
      if (over_limit()) {
        return false;
      }
    }
    if (cut_edges_.empty()) {
      return false;
    }
    halve_lone_edges();
    if (over_limit()) {
      return false;
    }
    compact();
    find_parts();
    separate();
    if (over_limit()) {
      return false;
    }
    mark_cut_off();
    return true;
  }

 private:
  bool over_limit() const {
    return overflowed_ || mesh_.sources.size() > kMostVertices ||
           triangles_.size() > kMostTriangles;
  }
  struct Segment {
    double x = 0.0;
    double y = 0.0;
    double dx = 0.0;
    double dy = 0.0;
    double length = 0.0;
  };

  std::size_t segment_count() const {
    return line_.closed ? line_.points.size() : line_.points.size() - 1;
  }

  Segment segment_at(std::size_t index) const {
    const Point2& a = line_.points[index];
    const Point2& b = line_.points[(index + 1) % line_.points.size()];
    Segment segment;
    segment.x = a[0];
    segment.y = a[1];
    segment.dx = double(b[0]) - a[0];
    segment.dy = double(b[1]) - a[1];
    segment.length = std::hypot(segment.dx, segment.dy);
    if (segment.length > 0.0) {
      segment.dx /= segment.length;
      segment.dy /= segment.length;
    }
    return segment;
  }

  Flat flatten(const float* point) const {
    const Vector3 offset = minus({point[0], point[1], point[2]}, line_.origin);
    return {dot(line_.right, offset), dot(line_.up, offset), dot(line_.normal, offset)};
  }

  bool within_depth(double height) const {
    return std::fabs(height) <= line_.depth;
  }

  // The triangles the line may touch, and the edges of every triangle that shares one of their
  // edges: a split edge is split for all its triangles, so no gap opens beside the cut.
  void choose_near() {
    double low[2] = {1e30, 1e30};
    double high[2] = {-1e30, -1e30};
    for (const Point2& point : line_.points) {
      for (int axis = 0; axis < 2; ++axis) {
        low[axis] = std::min(low[axis], double(point[axis]) - kOnLine);
        high[axis] = std::max(high[axis], double(point[axis]) + kOnLine);
      }
    }
    std::vector<std::uint8_t> near_place(flat_.size(), 0);
    for (std::uint32_t triangle = 0; triangle < triangles_.size(); ++triangle) {
      const auto& corners = triangles_[triangle].corners;
      const Flat& a = flat_[corners[0]];
      const Flat& b = flat_[corners[1]];
      const Flat& c = flat_[corners[2]];
      const bool outside =
          std::max({a.x, b.x, c.x}) < low[0] || std::min({a.x, b.x, c.x}) > high[0] ||
          std::max({a.y, b.y, c.y}) < low[1] || std::min({a.y, b.y, c.y}) > high[1] ||
          std::max({a.height, b.height, c.height}) < -line_.depth ||
          std::min({a.height, b.height, c.height}) > line_.depth;
      if (outside) {
        continue;
      }
      near_.push_back(triangle);
      for (const std::uint32_t corner : corners) {
        near_place[places_[corner]] = 1;
      }
    }
    is_near_.assign(triangles_.size(), 0);
    for (const std::uint32_t triangle : near_) {
      is_near_[triangle] = 1;
    }
    for (std::uint32_t triangle = 0; triangle < triangles_.size(); ++triangle) {
      int shared = 0;
      for (const std::uint32_t corner : triangles_[triangle].corners) {
        shared += near_place[places_[corner]];
      }
      if (shared >= 2) {
        add_edges(triangle);
      }
    }
  }

  // The number of the vertex's place: the first vertex that lay there. A texture seam is no gap for
  // the cut, because the vertices on both its sides have the same.
  std::uint32_t place_of(std::uint32_t vertex) {
    std::array<std::uint32_t, 3> bits{};
    for (int axis = 0; axis < 3; ++axis) {
      // Adding zero turns -0 into 0.
      const float value = mesh_.positions[std::size_t(vertex) * 3 + axis] + 0.0f;
      std::memcpy(&bits[axis], &value, sizeof(value));
    }
    return place_at_.emplace(bits, vertex).first->second;
  }

  void find_places() {
    place_at_.reserve(mesh_.sources.size());
    places_.reserve(mesh_.sources.size());
    for (std::uint32_t vertex = 0; vertex < mesh_.sources.size(); ++vertex) {
      places_.push_back(place_of(vertex));
    }
  }

  std::uint64_t edge_between(std::uint32_t a, std::uint32_t b) const {
    return edge_key(places_[a], places_[b]);
  }

  void add_edges(std::uint32_t triangle) {
    const auto& corners = triangles_[triangle].corners;
    for (int side = 0; side < 3; ++side) {
      edges_[edge_between(corners[side], corners[(side + 1) % 3])].push_back(triangle);
    }
  }

  void remove(std::uint32_t triangle) {
    const auto& corners = triangles_[triangle].corners;
    for (int side = 0; side < 3; ++side) {
      auto& users = edges_[edge_between(corners[side], corners[(side + 1) % 3])];
      users.erase(std::remove(users.begin(), users.end(), triangle), users.end());
    }
    triangles_[triangle].alive = false;
  }

  void add(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t parent) {
    const auto triangle = std::uint32_t(triangles_.size());
    triangles_.push_back({{a, b, c}, triangles_[parent].source, true});
    is_near_.push_back(is_near_[parent]);
    if (is_near_[parent]) {
      near_.push_back(triangle);
    }
    add_edges(triangle);
  }

  // A vertex mixed from the corners given, whose sources all lie in one original triangle.
  template <std::size_t Count>
  std::uint32_t mix(const std::array<std::uint32_t, Count>& corners,
                    const std::array<double, Count>& shares) {
    std::array<std::pair<std::uint32_t, double>, 9> parts{};
    std::size_t used = 0;
    double position[3] = {0.0, 0.0, 0.0};
    for (std::size_t corner = 0; corner < Count; ++corner) {
      const Source& source = mesh_.sources[corners[corner]];
      for (int axis = 0; axis < 3; ++axis) {
        position[axis] += shares[corner] * mesh_.positions[corners[corner] * 3 + axis];
      }
      for (std::size_t part = 0; part < 3; ++part) {
        const double share = shares[corner] * source.shares[part];
        if (share == 0.0) {
          continue;
        }
        const auto end = parts.begin() + std::ptrdiff_t(used);
        const auto found = std::find_if(parts.begin(), end, [&](const auto& entry) {
          return entry.first == source.vertices[part];
        });
        if (found != end) {
          found->second += share;
        } else {
          parts[used++] = {source.vertices[part], share};
        }
      }
    }
    std::sort(parts.begin(), parts.begin() + std::ptrdiff_t(used),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    Source source;
    double sum = 0.0;
    for (std::size_t part = 0; part < std::min<std::size_t>(used, 3); ++part) {
      sum += parts[part].second;
    }
    for (std::size_t part = 0; part < 3; ++part) {
      source.vertices[part] = part < used ? parts[part].first : parts[0].first;
      source.shares[part] = part < used ? float(parts[part].second / sum) : 0.0f;
    }
    const auto vertex = std::uint32_t(mesh_.sources.size());
    mesh_.sources.push_back(source);
    for (const double value : position) {
      mesh_.positions.push_back(float(value));
    }
    flat_.push_back(flatten(&mesh_.positions[std::size_t(vertex) * 3]));
    places_.push_back(place_of(vertex));
    return vertex;
  }

  bool before(std::uint32_t a, std::uint32_t b) const {
    const float* first = &mesh_.positions[std::size_t(a) * 3];
    const float* second = &mesh_.positions[std::size_t(b) * 3];
    return std::lexicographical_compare(first, first + 3, second, second + 3);
  }

  // Splits the edge for every triangle that has it. Along a texture seam the triangles of each side
  // have vertices of their own; mixing always in the order of the places gives both the very same
  // new place.
  void split_edge(std::uint32_t a, std::uint32_t b, double share_of_b) {
    if (over_limit()) {
      return;
    }
    if (before(b, a)) {
      std::swap(a, b);
      share_of_b = 1.0 - share_of_b;
    }
    const std::uint32_t first = places_[a];
    const std::uint32_t second = places_[b];
    std::unordered_map<std::uint64_t, std::uint32_t> middles;
    const auto middle_of = [&](std::uint32_t from, std::uint32_t to) {
      const auto [entry, added] = middles.emplace((std::uint64_t(from) << 32) | to, 0);
      if (added) {
        entry->second = mix<2>({from, to}, std::array<double, 2>{1.0 - share_of_b, share_of_b});
      }
      return entry->second;
    };
    const std::uint32_t middle = places_[middle_of(a, b)];
    if (over_limit()) {
      return;
    }
    if (cut_edges_.erase(edge_key(first, second)) != 0) {
      // The line crosses itself here.
      cut_edges_.insert(edge_key(first, middle));
      cut_edges_.insert(edge_key(middle, second));
    }
    const std::vector<std::uint32_t> users = edges_[edge_key(first, second)];
    for (const std::uint32_t triangle : users) {
      if (over_limit()) {
        return;
      }
      const auto corners = triangles_[triangle].corners;
      for (int side = 0; side < 3; ++side) {
        const std::uint32_t from = corners[side];
        const std::uint32_t to = corners[(side + 1) % 3];
        const std::uint32_t other = corners[(side + 2) % 3];
        const bool forward = places_[from] == first && places_[to] == second;
        if (forward || (places_[from] == second && places_[to] == first)) {
          const std::uint32_t between = forward ? middle_of(from, to) : middle_of(to, from);
          remove(triangle);
          add(from, between, other, triangle);
          add(between, to, other, triangle);
          break;
        }
      }
    }
  }

  // Makes a point of the line a vertex of every layer it lies in.
  void insert_point(const Point2& point) {
    const std::size_t count = near_.size();
    for (std::size_t index = 0; index < count; ++index) {
      if (over_limit()) {
        return;
      }
      if (triangles_[near_[index]].alive) {
        insert_in(near_[index], point);
      }
    }
  }

  // Makes a point a vertex of a triangle when it lies in it, no deeper than the cut goes.
  void insert_in(std::uint32_t triangle, const Point2& point) {
    const auto corners = triangles_[triangle].corners;
    const Flat& a = flat_[corners[0]];
    const Flat& b = flat_[corners[1]];
    const Flat& c = flat_[corners[2]];
    const double area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (std::fabs(area) < 1e-12) {
      return;
    }
    const double x = point[0] - a.x;
    const double y = point[1] - a.y;
    const double of_b = (x * (c.y - a.y) - (c.x - a.x) * y) / area;
    const double of_c = ((b.x - a.x) * y - x * (b.y - a.y)) / area;
    const std::array<double, 3> shares = {1.0 - of_b - of_c, of_b, of_c};
    if (*std::min_element(shares.begin(), shares.end()) < -1e-6 ||
        std::fabs(shares[0] * a.height + of_b * b.height + of_c * c.height) >
            line_.depth + kOnLine) {
      return;
    }
    place_in(triangle, corners, shares, point, std::fabs(area));
  }

  void place_in(std::uint32_t triangle, const std::array<std::uint32_t, 3>& corners,
                const std::array<double, 3>& shares, const Point2& point, double area) {
    for (const std::uint32_t corner : corners) {
      if (std::hypot(flat_[corner].x - point[0], flat_[corner].y - point[1]) <= kAtVertex) {
        return;
      }
    }
    int nearest = 0;
    double least = std::numeric_limits<double>::max();
    for (int corner = 0; corner < 3; ++corner) {
      const Flat& from = flat_[corners[(corner + 1) % 3]];
      const Flat& to = flat_[corners[(corner + 2) % 3]];
      const double away = shares[corner] * area / std::hypot(to.x - from.x, to.y - from.y);
      if (away < least) {
        least = away;
        nearest = corner;
      }
    }
    if (least <= kAtVertex) {
      // The nearest place on that edge. Going there towards the corner across it would lead far off
      // in a thin triangle.
      const std::uint32_t from = corners[(nearest + 1) % 3];
      const std::uint32_t to = corners[(nearest + 2) % 3];
      const double x = flat_[to].x - flat_[from].x;
      const double y = flat_[to].y - flat_[from].y;
      const double way = (point[0] - flat_[from].x) * x + (point[1] - flat_[from].y) * y;
      split_edge(from, to, std::clamp(way / (x * x + y * y), 0.0, 1.0));
      return;
    }
    split_inside(triangle, corners, shares);
  }

  void split_inside(std::uint32_t triangle, const std::array<std::uint32_t, 3>& corners,
                    const std::array<double, 3>& shares) {
    const std::uint32_t middle = mix<3>(corners, shares);
    remove(triangle);
    for (int side = 0; side < 3; ++side) {
      add(corners[side], corners[(side + 1) % 3], middle, triangle);
    }
  }

  // A cut that lies within one triangle has its two ends only, which stay whole: it needs a place
  // between them to open at.
  void halve_lone_edges() {
    std::unordered_map<std::uint32_t, int> uses;
    for (const std::uint64_t key : cut_edges_) {
      ++uses[std::uint32_t(key >> 32)];
      ++uses[std::uint32_t(key)];
    }
    const std::vector<std::uint64_t> edges(cut_edges_.begin(), cut_edges_.end());
    for (const std::uint64_t key : edges) {
      if (over_limit()) {
        return;
      }
      const auto a = std::uint32_t(key >> 32);
      const auto b = std::uint32_t(key);
      if (uses[a] == 1 && uses[b] == 1) {
        split_edge(a, b, 0.5);
      }
    }
  }

  // The vertex's distance from the segment's line, left positive; 0 on it.
  double distance(const Segment& segment, std::uint32_t vertex) const {
    const Flat& point = flat_[vertex];
    const double value = segment.dx * (point.y - segment.y) - segment.dy * (point.x - segment.x);
    return std::fabs(value) <= kOnLine ? 0.0 : value;
  }

  double along(const Segment& segment, const Flat& point) const {
    return segment.dx * (point.x - segment.x) + segment.dy * (point.y - segment.y);
  }

  bool on_segment(const Segment& segment, double from, double to, std::uint32_t a,
                  std::uint32_t b) const {
    const double middle = (from + to) / 2.0;
    return middle > 0.0 && middle < segment.length &&
           within_depth((flat_[a].height + flat_[b].height) / 2.0);
  }

  // Makes a vertex where the line leaves its depth inside a triangle or on an edge, so that the cut
  // ends there.
  void end_at_depth(const Segment& segment) {
    // Triangles made on the way are looked at in their turn: one can lie across both ends.
    for (std::size_t at = 0; at < near_.size(); ++at) {
      if (over_limit()) {
        return;
      }
      const std::uint32_t triangle = near_[at];
      if (!triangles_[triangle].alive) {
        continue;
      }
      const auto corners = triangles_[triangle].corners;
      if (std::all_of(corners.begin(), corners.end(),
                      [&](std::uint32_t corner) { return within_depth(flat_[corner].height); })) {
        continue;
      }
      if (const auto shares = end_in(segment, corners)) {
        place_end(triangle, corners, *shares);
      }
    }
  }

  // Where in a triangle the depth ends or begins between two of the line's crossings of its border,
  // as shares of its corners.
  std::optional<std::array<double, 3>> end_in(const Segment& segment,
                                              const std::array<std::uint32_t, 3>& corners) const {
    std::vector<std::array<double, 3>> crossings;
    for (std::size_t side = 0; side < 3; ++side) {
      const std::size_t next = (side + 1) % 3;
      const double from = distance(segment, corners[side]);
      const double to = distance(segment, corners[next]);
      std::array<double, 3> shares{};
      if (from == 0.0) {
        shares[side] = 1.0;
        crossings.push_back(shares);
      } else if (from * to < 0.0) {
        shares[next] = from / (from - to);
        shares[side] = 1.0 - shares[next];
        crossings.push_back(shares);
      }
    }
    // A triangle that stands on the line has all three corners there.
    for (std::size_t one = 0; one < crossings.size(); ++one) {
      for (std::size_t other = one + 1; other < crossings.size(); ++other) {
        const auto share = share_to_depth(mixed(corners, crossings[one]).height,
                                          mixed(corners, crossings[other]).height);
        if (!share) {
          continue;
        }
        std::array<double, 3> end{};
        for (std::size_t corner = 0; corner < 3; ++corner) {
          end[corner] = crossings[one][corner] * (1.0 - *share) + crossings[other][corner] * *share;
        }
        const double where = along(segment, mixed(corners, end));
        if (where > 0.0 && where < segment.length) {
          return end;
        }
      }
    }
    return std::nullopt;
  }

  Flat mixed(const std::array<std::uint32_t, 3>& corners,
             const std::array<double, 3>& shares) const {
    Flat point{};
    for (std::size_t corner = 0; corner < 3; ++corner) {
      point.x += flat_[corners[corner]].x * shares[corner];
      point.y += flat_[corners[corner]].y * shares[corner];
      point.height += flat_[corners[corner]].height * shares[corner];
    }
    return point;
  }

  // As place_in, but near is meant in space: cloth that runs into the depth has all its places
  // close together on the line's plane.
  void place_end(std::uint32_t triangle, const std::array<std::uint32_t, 3>& corners,
                 const std::array<double, 3>& shares) {
    const Flat end = mixed(corners, shares);
    for (std::size_t corner = 0; corner < 3; ++corner) {
      if (apart(flat_[corners[corner]], end) <= kAtVertex) {
        return;
      }
    }
    for (std::size_t corner = 0; corner < 3; ++corner) {
      const std::uint32_t from = corners[(corner + 1) % 3];
      const std::uint32_t to = corners[(corner + 2) % 3];
      const double along_edge = shares[(corner + 1) % 3] + shares[(corner + 2) % 3];
      const double share = shares[(corner + 2) % 3] / along_edge;
      if (along_edge > 0.0 && apart(between(flat_[from], flat_[to], share), end) <= kAtVertex) {
        split_edge(from, to, share);
        return;
      }
    }
    split_inside(triangle, corners, shares);
  }

  static double apart(const Flat& a, const Flat& b) {
    return std::hypot(a.x - b.x, a.y - b.y, a.height - b.height);
  }

  static Flat between(const Flat& from, const Flat& to, double share) {
    return {from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share,
            from.height + (to.height - from.height) * share};
  }

  // Where on the way from one height to another the depth ends or begins, well between them.
  std::optional<double> share_to_depth(double from, double to) const {
    for (const double limit : {double(line_.depth), -double(line_.depth)}) {
      const double before = from - limit;
      const double after = to - limit;
      if (before * after < 0.0 && std::min(std::fabs(before), std::fabs(after)) > kOnLine) {
        return before / (before - after);
      }
    }
    return std::nullopt;
  }

  void cut_segment(std::size_t index) {
    const Segment segment = segment_at(index);
    if (segment.length <= kOnLine || over_limit()) {
      return;
    }
    end_at_depth(segment);
    if (over_limit()) {
      return;
    }
    // Triangles made by a split are appended and looked at in their turn.
    for (std::size_t at = 0; at < near_.size(); ++at) {
      if (over_limit()) {
        return;
      }
      const std::uint32_t triangle = near_[at];
      if (!triangles_[triangle].alive) {
        continue;
      }
      const auto corners = triangles_[triangle].corners;
      for (int side = 0; side < 3; ++side) {
        const std::uint32_t a = corners[side];
        const std::uint32_t b = corners[(side + 1) % 3];
        const double from = distance(segment, a);
        const double to = distance(segment, b);
        if (from * to >= 0.0) {
          continue;
        }
        const double share = from / (from - to);
        const Flat crossing = between(flat_[a], flat_[b], share);
        const double where = along(segment, crossing);
        // Not past the ends either: a vertex just beyond one would stand in the next segment's way.
        if (where <= 0.0 || where >= segment.length || !within_depth(crossing.height)) {
          continue;
        }
        split_edge(a, b, share);
        break;
      }
    }
    for (const std::uint32_t triangle : near_) {
      if (!triangles_[triangle].alive) {
        continue;
      }
      const auto& corners = triangles_[triangle].corners;
      for (int side = 0; side < 3; ++side) {
        const std::uint32_t a = corners[side];
        const std::uint32_t b = corners[(side + 1) % 3];
        if (distance(segment, a) == 0.0 && distance(segment, b) == 0.0 &&
            on_segment(segment, along(segment, flat_[a]), along(segment, flat_[b]), a, b)) {
          cut_edges_.insert(edge_between(a, b));
        }
      }
    }
  }

  void compact() {
    std::vector<std::uint32_t> order;
    for (std::uint32_t triangle = 0; triangle < triangles_.size(); ++triangle) {
      if (triangles_[triangle].alive) {
        order.push_back(triangle);
      }
    }
    std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) {
      return triangles_[a].source < triangles_[b].source;
    });
    mesh_.indices.reserve(order.size() * 3);
    for (const std::uint32_t triangle : order) {
      for (const std::uint32_t corner : triangles_[triangle].corners) {
        mesh_.indices.push_back(corner);
      }
      mesh_.triangle_sources.push_back(triangles_[triangle].source);
    }
  }

  // Finds the corners on the cut and the parts it leaves.
  void find_parts() {
    const std::size_t triangle_count = mesh_.indices.size() / 3;
    Groups groups(triangle_count);
    std::unordered_map<std::uint64_t, std::uint32_t> first_user;
    first_user.reserve(triangle_count * 2);
    on_cut_.assign(places_.size(), 0);
    is_cut_.assign(mesh_.indices.size(), 0);
    for (std::uint32_t corner = 0; corner < mesh_.indices.size(); ++corner) {
      const std::uint32_t triangle = corner / 3;
      const std::uint32_t next = triangle * 3 + (corner + 1) % 3;
      const std::uint32_t a = places_[mesh_.indices[corner]];
      const std::uint32_t b = places_[mesh_.indices[next]];
      const std::uint64_t key = edge_key(a, b);
      if (cut_edges_.count(key) != 0) {
        is_cut_[corner] = 1;
        on_cut_[a] = 1;
        on_cut_[b] = 1;
        continue;
      }
      const auto [entry, added] = first_user.emplace(key, triangle);
      if (!added) {
        groups.join(entry->second, triangle);
      }
    }
    components_.resize(triangle_count);
    for (std::uint32_t triangle = 0; triangle < triangle_count; ++triangle) {
      components_[triangle] = groups.find(triangle);
    }
  }

  // Around every place on the cut the triangles fall into fans that the cut keeps apart. Each fan
  // after the first gets vertices of its own.
  void separate() {
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> corners_at;
    for (std::uint32_t corner = 0; corner < mesh_.indices.size(); ++corner) {
      const std::uint32_t place = places_[mesh_.indices[corner]];
      if (on_cut_[place]) {
        corners_at[place].push_back(corner);
      }
    }
    std::vector<std::uint32_t> places;
    for (const auto& entry : corners_at) {
      places.push_back(entry.first);
    }
    std::sort(places.begin(), places.end());
    mesh_.sides.assign(mesh_.sources.size(), 0);
    for (const std::uint32_t place : places) {
      separate_at(place, corners_at[place]);
      if (over_limit()) {
        return;
      }
    }
    note_open_ends(places);
  }

  void separate_at(std::uint32_t place, const std::vector<std::uint32_t>& corners) {
    Groups fans(corners.size());
    std::unordered_map<std::uint32_t, std::uint32_t> spokes;
    for (std::uint32_t index = 0; index < corners.size(); ++index) {
      const std::uint32_t corner = corners[index];
      const std::uint32_t triangle = corner / 3;
      const std::uint32_t next = triangle * 3 + (corner + 1) % 3;
      const std::uint32_t previous = triangle * 3 + (corner + 2) % 3;
      // The edges to the next corner and from the previous one.
      const std::pair<std::uint32_t, bool> ends[2] = {
          {places_[mesh_.indices[next]], is_cut_[corner] != 0},
          {places_[mesh_.indices[previous]], is_cut_[previous] != 0}};
      for (const auto& [end, is_cut] : ends) {
        if (is_cut) {
          continue;
        }
        const auto [entry, added] = spokes.emplace(end, index);
        if (!added) {
          fans.join(entry->second, index);
        }
      }
    }
    std::vector<std::uint32_t> roots;
    for (std::uint32_t index = 0; index < corners.size(); ++index) {
      const std::uint32_t root = fans.find(index);
      if (std::find(roots.begin(), roots.end(), root) == roots.end()) {
        roots.push_back(root);
      }
    }
    if (roots.size() < 2) {
      return;
    }
    parted_.push_back(place);
    // The vertices an earlier fan took, which a later one must copy.
    std::vector<std::uint32_t> taken;
    for (const std::uint32_t root : roots) {
      std::unordered_map<std::uint32_t, std::uint32_t> copies;
      std::vector<std::uint32_t> own;
      double side = 0.0;
      for (std::uint32_t index = 0; index < corners.size(); ++index) {
        if (fans.find(index) != root) {
          continue;
        }
        side += side_of(corners[index] / 3);
        std::uint32_t& vertex = mesh_.indices[corners[index]];
        const bool shared = std::find(taken.begin(), taken.end(), vertex) != taken.end();
        if (shared) {
          const auto [entry, added] = copies.emplace(vertex, 0);
          if (added) {
            if (mesh_.sources.size() >= kMostVertices) {
              overflowed_ = true;
              return;
            }
            entry->second = copy_vertex(vertex);
          }
          vertex = entry->second;
        }
        own.push_back(vertex);
      }
      for (const std::uint32_t vertex : own) {
        mesh_.sides[vertex] = side > 0.0 ? 1 : -1;
      }
      taken.insert(taken.end(), own.begin(), own.end());
    }
  }

  // The line's ends may lie beside the cloth, so the first and the last place cut tell whether the
  // cloth is cut through there.
  void note_open_ends(const std::vector<std::uint32_t>& places) {
    if (line_.closed) {
      return;
    }
    const auto along = [&](std::uint32_t place) {
      return nearest_on(line_, {float(flat_[place].x), float(flat_[place].y)}).along;
    };
    float first = line_length(line_);
    float last = 0.0f;
    for (const std::uint32_t place : places) {
      first = std::min(first, along(place));
      last = std::max(last, along(place));
    }
    for (const std::uint32_t place : parted_) {
      mesh_.open_start = mesh_.open_start || along(place) <= first + 2.0f * float(kOnLine);
      mesh_.open_end = mesh_.open_end || along(place) >= last - 2.0f * float(kOnLine);
    }
  }

  // The size of a triangle on the plane, signed by its side of the line.
  double side_of(std::uint32_t triangle) const {
    Point2 middle{0, 0};
    for (int corner = 0; corner < 3; ++corner) {
      const Flat& point = flat_[mesh_.indices[std::size_t(triangle) * 3 + corner]];
      middle[0] += float(point.x / 3.0);
      middle[1] += float(point.y / 3.0);
    }
    return nearest_on(line_, middle).side;
  }

  std::uint32_t copy_vertex(std::uint32_t vertex) {
    const auto copy = std::uint32_t(mesh_.sources.size());
    mesh_.sources.push_back(Source(mesh_.sources[vertex]));
    for (int axis = 0; axis < 3; ++axis) {
      const float value = mesh_.positions[std::size_t(vertex) * 3 + axis];
      mesh_.positions.push_back(value);
    }
    flat_.push_back(Flat(flat_[vertex]));
    places_.push_back(std::uint32_t(places_[vertex]));
    mesh_.sides.push_back(0);
    return copy;
  }

  // Where the two sides of a cut edge no longer hang together anywhere, the part on the falling
  // side is off, and with it what lies loose on it (a trim, buttons).
  void mark_cut_off() {
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> users;
    std::unordered_map<std::uint32_t, double> sides;
    for (std::uint32_t corner = 0; corner < is_cut_.size(); ++corner) {
      if (is_cut_[corner]) {
        const std::uint32_t triangle = corner / 3;
        const std::uint32_t next = triangle * 3 + (corner + 1) % 3;
        users[edge_key(places_[mesh_.indices[corner]], places_[mesh_.indices[next]])].push_back(
            components_[triangle]);
        sides[components_[triangle]] += side_of(triangle);
      }
    }
    // The parts the line parts from another one.
    std::unordered_map<std::uint32_t, double> parted;
    for (const auto& [edge, parts] : users) {
      if (std::any_of(parts.begin(), parts.end(),
                      [&](std::uint32_t part) { return part != parts.front(); })) {
        for (const std::uint32_t part : parts) {
          parted[part] = sides[part];
        }
      }
    }
    const double falling = falling_side(parted);
    std::unordered_map<std::uint32_t, std::uint8_t> off;
    for (const auto& [part, side] : parted) {
      if (side * falling > 0.0) {
        off[part] = 1;
      }
    }
    if (!off.empty()) {
      add_loose(sides, falling, off);
    }
    mesh_.cut_off.assign(components_.size(), 0);
    for (std::uint32_t triangle = 0; triangle < components_.size(); ++triangle) {
      mesh_.cut_off[triangle] = off.count(components_[triangle]) != 0 ? 1 : 0;
    }
  }

  // The side on which cloth falls, -1 for the right and +1 for the left: inside a closed line, or
  // as an open one says. `sides`: the parts the line parts and the side of it each lies on.
  double falling_side(const std::unordered_map<std::uint32_t, double>& sides) const {
    if (!line_.closed && line_.falls != Falls::Smaller) {
      return line_.falls == Falls::Left ? 1.0 : -1.0;
    }
    if (!line_.closed) {
      return left_over_right(sides) < 0.0 ? 1.0 : -1.0;
    }
    double turned = 0.0;
    for (std::size_t index = 0; index < line_.points.size(); ++index) {
      const Point2& a = line_.points[index];
      const Point2& b = line_.points[(index + 1) % line_.points.size()];
      turned += double(a[0]) * b[1] - double(b[0]) * a[1];
    }
    return turned > 0.0 ? 1.0 : -1.0;
  }

  // How much more cloth the parts left of the line have than those right of it, square metres.
  double left_over_right(const std::unordered_map<std::uint32_t, double>& sides) const {
    double more = 0.0;
    for (std::size_t triangle = 0; triangle < components_.size(); ++triangle) {
      if (const auto part = sides.find(components_[triangle]); part != sides.end()) {
        more += part->second > 0.0 ? area_of(triangle) : -area_of(triangle);
      }
    }
    return more;
  }

  double area_of(std::size_t triangle) const {
    const std::uint32_t* corners = &mesh_.indices[triangle * 3];
    return length_of(across(place_at(mesh_.positions, corners[0]),
                            place_at(mesh_.positions, corners[1]),
                            place_at(mesh_.positions, corners[2]))) /
           2.0;
  }

  // A part the cut did not touch falls when all of it lies on the falling side and the cut part
  // nearest to it falls.
  void add_loose(const std::unordered_map<std::uint32_t, double>& touched, double falling,
                 std::unordered_map<std::uint32_t, std::uint8_t>& off) const {
    struct Loose {
      Vector3 middle{};
      float corners = 0.0f;
      bool falls = true;
    };
    std::unordered_map<std::uint32_t, Loose> parts;
    for (std::size_t corner = 0; corner < mesh_.indices.size(); ++corner) {
      const std::uint32_t component = components_[corner / 3];
      if (touched.count(component) != 0) {
        continue;
      }
      const std::uint32_t vertex = mesh_.indices[corner];
      Loose& part = parts[component];
      part.corners += 1.0f;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        part.middle[axis] += mesh_.positions[std::size_t(vertex) * 3 + axis];
      }
      const Point2 flat{float(flat_[vertex].x), float(flat_[vertex].y)};
      part.falls = part.falls && nearest_on(line_, flat).side * falling > 0.0;
    }
    std::vector<std::uint32_t> fallen;
    for (auto& [component, part] : parts) {
      for (float& value : part.middle) {
        value /= part.corners;
      }
      if (part.falls && off.count(nearest_touched(touched, part.middle)) != 0) {
        fallen.push_back(component);
      }
    }
    for (const std::uint32_t component : fallen) {
      off[component] = 1;
    }
  }

  std::uint32_t nearest_touched(const std::unordered_map<std::uint32_t, double>& touched,
                                const Vector3& point) const {
    std::uint32_t nearest = 0;
    float least = std::numeric_limits<float>::max();
    for (std::size_t corner = 0; corner < mesh_.indices.size(); ++corner) {
      const float* at = &mesh_.positions[std::size_t(mesh_.indices[corner]) * 3];
      const float away = std::hypot(at[0] - point[0], at[1] - point[1], at[2] - point[2]);
      if (away < least && touched.count(components_[corner / 3]) != 0) {
        least = away;
        nearest = components_[corner / 3];
      }
    }
    return nearest;
  }

  const CutLine& line_;
  CutMesh& mesh_;
  std::vector<Flat> flat_;
  std::vector<Triangle> triangles_;
  std::vector<std::uint32_t> near_;
  std::vector<std::uint8_t> is_near_;
  // Both by edge_between.
  std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> edges_;
  std::unordered_set<std::uint64_t> cut_edges_;
  // place_of each vertex.
  std::vector<std::uint32_t> places_;
  std::unordered_map<std::array<std::uint32_t, 3>, std::uint32_t, PositionHash> place_at_;
  std::vector<std::uint8_t> on_cut_;
  // The places on the cut where its sides no longer hold together.
  std::vector<std::uint32_t> parted_;
  // For each corner, whether the edge to the triangle's next corner is cut.
  std::vector<std::uint8_t> is_cut_;
  std::vector<std::uint32_t> components_;
  bool overflowed_ = false;
};

bool usable(const CutLine& line) {
  if (line.points.size() < (line.closed ? 3u : 2u) || line.points.size() > kMostPoints ||
      !(line.depth > 0.0f) || line.depth > kMostDepth) {
    return false;
  }
  for (const Point2& point : line.points) {
    if (!std::isfinite(point[0]) || !std::isfinite(point[1])) {
      return false;
    }
  }
  return line_length(line) > 4.0f * float(kOnLine);
}

}  // namespace

float line_length(const CutLine& line) {
  double length = 0.0;
  const std::size_t count = line.points.size();
  for (std::size_t index = 0; index + (line.closed ? 0 : 1) < count; ++index) {
    const Point2& a = line.points[index];
    const Point2& b = line.points[(index + 1) % count];
    length += std::hypot(double(b[0]) - a[0], double(b[1]) - a[1]);
  }
  return float(length);
}

Nearest nearest_on(const CutLine& line, const Point2& point) {
  Nearest nearest;
  double best = 1e30;
  double start = 0.0;
  const std::size_t count = line.points.size();
  for (std::size_t index = 0; index + (line.closed ? 0 : 1) < count; ++index) {
    const Point2& a = line.points[index];
    const Point2& b = line.points[(index + 1) % count];
    const double dx = double(b[0]) - a[0];
    const double dy = double(b[1]) - a[1];
    const double length = std::hypot(dx, dy);
    if (length <= 0.0) {
      continue;
    }
    const double x = double(point[0]) - a[0];
    const double y = double(point[1]) - a[1];
    const double along = std::clamp((x * dx + y * dy) / length, 0.0, length);
    const double distance = std::hypot(x - dx / length * along, y - dy / length * along);
    const double side = (dx * y - dy * x) / length;
    // At a bend two segments are equally near; the one the point lies more squarely beside tells
    // its side.
    const bool nearer = distance < best - 1e-7;
    const bool as_near = distance < best + 1e-7 && std::fabs(side) > std::fabs(nearest.side);
    if (nearer || as_near) {
      best = std::min(best, distance);
      nearest.along = float(start + along);
      nearest.distance = float(distance);
      nearest.side = float(side);
      nearest.direction = {float(dx / length), float(dy / length)};
    }
    start += length;
  }
  return nearest;
}

Point2 project(const CutLine& line, const float* point) {
  const Vector3 offset = minus({point[0], point[1], point[2]}, line.origin);
  return {dot(line.right, offset), dot(line.up, offset)};
}

bool cut_mesh(const std::vector<float>& positions, const std::vector<std::uint32_t>& indices,
              const CutLine& line, CutMesh& result) {
  if (!usable(line) || positions.size() % 3 != 0 || indices.size() % 3 != 0) {
    return false;
  }
  const std::size_t vertex_count = positions.size() / 3;
  for (const std::uint32_t index : indices) {
    if (index >= vertex_count) {
      return false;
    }
  }
  if (!Cutter(positions, indices, line, result).run()) {
    result = CutMesh{};
    return false;
  }
  const bool falls =
      std::find(result.cut_off.begin(), result.cut_off.end(), 1) != result.cut_off.end();
  if (falls || !(line.closed || (result.open_start && result.open_end))) {
    return true;
  }
  // Once in thousands of lines one runs so close by a vertex that the cut has a gap and what it
  // goes round still hangs on. A tenth of a millimetre beside it does not.
  CutLine beside = line;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    beside.origin[axis] += kBeside * (line.right[axis] + 0.5f * line.up[axis]);
  }
  CutMesh again;
  if (Cutter(positions, indices, beside, again).run() &&
      std::find(again.cut_off.begin(), again.cut_off.end(), 1) != again.cut_off.end()) {
    result = std::move(again);
  }
  return true;
}

}  // namespace kcds::runtime::appearance::cut
