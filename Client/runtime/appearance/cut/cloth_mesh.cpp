#include "cloth_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>

namespace kcds::runtime::appearance::cut {
namespace {

// Edges below this share of the shortest are joined also where that folds the cloth: nobody sees so
// small a fold.
constexpr float kMayFold = 0.25f;

float apart(const Vector3& a, const Vector3& b) {
  return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

bool has(const ClothTriangle& triangle, std::uint32_t point) {
  return std::find(triangle.begin(), triangle.end(), point) != triangle.end();
}

class Joiner {
 public:
  Joiner(const std::vector<Vector3>& points, const std::vector<ClothTriangle>& triangles)
      : points_(points), triangles_(triangles), around_(points.size()) {
    cloth_.on.resize(points.size());
    std::iota(cloth_.on.begin(), cloth_.on.end(), 0u);
    kept_.assign(triangles.size(), true);
    for (std::uint32_t number = 0; number < triangles.size(); ++number) {
      for (const std::uint32_t point : triangles[number]) {
        around_[point].push_back(number);
      }
    }
  }

  JoinedCloth run(float shortest) {
    may_fold_ = shortest * kMayFold;
    // Joining changes the edges around it, so look again until nothing is joined any more.
    while (join_all(shortest)) {
    }
    for (std::uint32_t& on : cloth_.on) {
      while (cloth_.on[on] != on) {
        on = cloth_.on[on];
      }
    }
    for (std::size_t number = 0; number < triangles_.size(); ++number) {
      if (kept_[number]) {
        cloth_.triangles.push_back(triangles_[number]);
      }
    }
    return std::move(cloth_);
  }

 private:
  // The points a point has an edge with, and how many triangles each of the edges has.
  std::map<std::uint32_t, int> edges_of(std::uint32_t point) const {
    std::map<std::uint32_t, int> edges;
    for (const std::uint32_t number : around_[point]) {
      for (const std::uint32_t other : triangles_[number]) {
        if (other != point) {
          ++edges[other];
        }
      }
    }
    return edges;
  }

  static bool on_rim(const std::map<std::uint32_t, int>& edges) {
    return std::any_of(edges.begin(), edges.end(),
                       [](const auto& edge) { return edge.second == 1; });
  }

  float length_of(std::uint32_t a, std::uint32_t b) const {
    return apart(points_[a], points_[b]);
  }

  bool join_all(float shortest) {
    std::vector<std::tuple<float, std::uint32_t, std::uint32_t>> edges;
    for (std::size_t number = 0; number < triangles_.size(); ++number) {
      if (!kept_[number]) {
        continue;
      }
      for (std::size_t side = 0; side < 3; ++side) {
        const std::uint32_t a = triangles_[number][side];
        const std::uint32_t b = triangles_[number][(side + 1) % 3];
        const float length = length_of(a, b);
        if (length < shortest) {
          edges.emplace_back(length, std::min(a, b), std::max(a, b));
        }
      }
    }
    std::sort(edges.begin(), edges.end());
    bool any = false;
    for (const auto& [length, a, b] : edges) {
      if (cloth_.on[a] == a && cloth_.on[b] == b) {
        any |= join(a, b);
      }
    }
    return any;
  }

  bool join(std::uint32_t a, std::uint32_t b) {
    const auto of_a = edges_of(a);
    const auto of_b = edges_of(b);
    const auto edge = of_a.find(b);
    if (edge == of_a.end() || !stays_whole(of_a, of_b, edge->second)) {
      return false;
    }
    const bool a_on_rim = on_rim(of_a);
    const bool b_on_rim = on_rim(of_b);
    if (a_on_rim && b_on_rim && edge->second != 1) {
      // It would pinch the cloth together between two rims.
      return false;
    }
    // The rim keeps its place.
    if (!a_on_rim && b_on_rim) {
      return move(a, b);
    }
    return move(b, a) || (a_on_rim == b_on_rim && move(a, b));
  }

  // Whether the points next to both ends are just those of the triangles that go, and each of them
  // has others left.
  bool stays_whole(const std::map<std::uint32_t, int>& of_a,
                   const std::map<std::uint32_t, int>& of_b, int triangles) const {
    int common = 0;
    for (const auto& [point, count] : of_a) {
      if (of_b.count(point) == 0) {
        continue;
      }
      ++common;
      if (around_[point].size() < 2) {
        return false;
      }
    }
    return common == triangles;
  }

  // Whether a triangle turns over when `from` goes to `to`.
  bool folds(std::uint32_t from, std::uint32_t to) const {
    for (const std::uint32_t number : around_[from]) {
      ClothTriangle moved = triangles_[number];
      if (has(moved, to)) {
        continue;
      }
      const Vector3 before = across(points_[moved[0]], points_[moved[1]], points_[moved[2]]);
      std::replace(moved.begin(), moved.end(), from, to);
      const Vector3 after = across(points_[moved[0]], points_[moved[1]], points_[moved[2]]);
      if (dot(before, after) <= 0.0f) {
        return true;
      }
    }
    return false;
  }

  bool move(std::uint32_t from, std::uint32_t to) {
    if (length_of(from, to) > may_fold_ && folds(from, to)) {
      return false;
    }
    for (const std::uint32_t number : around_[from]) {
      ClothTriangle& triangle = triangles_[number];
      if (!has(triangle, to)) {
        std::replace(triangle.begin(), triangle.end(), from, to);
        around_[to].push_back(number);
        continue;
      }
      kept_[number] = false;
      for (const std::uint32_t point : triangle) {
        if (point != from) {
          std::erase(around_[point], number);
        }
      }
    }
    around_[from].clear();
    cloth_.on[from] = to;
    return true;
  }

  const std::vector<Vector3>& points_;
  std::vector<ClothTriangle> triangles_;
  // The numbers of the triangles at each point.
  std::vector<std::vector<std::uint32_t>> around_;
  std::vector<bool> kept_;
  JoinedCloth cloth_;
  float may_fold_ = 0.0f;
};

// The points the triangles have, in order.
std::vector<std::uint32_t> named_by(const std::vector<ClothTriangle>& triangles) {
  std::set<std::uint32_t> named;
  for (const ClothTriangle& triangle : triangles) {
    named.insert(triangle.begin(), triangle.end());
  }
  return {named.begin(), named.end()};
}

// Puts every point that triangles have on the first one closer than `close`.
void join_close(const std::vector<Vector3>& points, float close, JoinedCloth& cloth) {
  // The points that stay, by the cube of `close` they lie in.
  std::map<std::array<int, 3>, std::vector<std::uint32_t>> cubes;
  const auto cube_of = [&](const Vector3& place) {
    std::array<int, 3> cube{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      cube[axis] = int(std::floor(place[axis] / close));
    }
    return cube;
  };
  const auto near_one = [&](std::uint32_t point) {
    const std::array<int, 3> cube = cube_of(points[point]);
    for (int number = 0; number < 27; ++number) {
      const auto there = cubes.find(
          {cube[0] + number % 3 - 1, cube[1] + number / 3 % 3 - 1, cube[2] + number / 9 - 1});
      if (there == cubes.end()) {
        continue;
      }
      for (const std::uint32_t other : there->second) {
        if (apart(points[point], points[other]) < close) {
          return other;
        }
      }
    }
    return point;
  };
  std::map<std::uint32_t, std::uint32_t> moved;
  for (const std::uint32_t point : named_by(cloth.triangles)) {
    const std::uint32_t to = near_one(point);
    if (to == point) {
      cubes[cube_of(points[point])].push_back(point);
    } else {
      moved[point] = to;
    }
  }
  const auto move = [&](std::uint32_t& point) {
    const auto to = moved.find(point);
    point = to == moved.end() ? point : to->second;
  };
  std::for_each(cloth.on.begin(), cloth.on.end(), move);
  for (ClothTriangle& triangle : cloth.triangles) {
    std::for_each(triangle.begin(), triangle.end(), move);
  }
}

// Leaves out every triangle that lost a side, lies on another one or runs along an edge the same
// way as another one. The larger ones stay.
void drop_misfits(const std::vector<Vector3>& points, std::vector<ClothTriangle>& triangles) {
  std::vector<std::pair<float, std::size_t>> by_size;
  for (std::size_t number = 0; number < triangles.size(); ++number) {
    const auto [a, b, c] = triangles[number];
    const Vector3 size = across(points[a], points[b], points[c]);
    by_size.emplace_back(-dot(size, size), number);
  }
  std::sort(by_size.begin(), by_size.end());
  std::set<std::pair<std::uint32_t, std::uint32_t>> edges;
  std::set<ClothTriangle> taken;
  std::vector<ClothTriangle> fitting;
  for (const auto& [size, number] : by_size) {
    const ClothTriangle& triangle = triangles[number];
    const std::array<std::pair<std::uint32_t, std::uint32_t>, 3> sides = {
        {{triangle[0], triangle[1]}, {triangle[1], triangle[2]}, {triangle[2], triangle[0]}}};
    ClothTriangle sorted = triangle;
    std::sort(sorted.begin(), sorted.end());
    const bool fits = std::none_of(sides.begin(), sides.end(), [&](const auto& side) {
      return side.first == side.second || edges.count(side) != 0;
    });
    if (fits && taken.insert(sorted).second) {
      edges.insert(sides.begin(), sides.end());
      fitting.push_back(triangle);
    }
  }
  triangles = std::move(fitting);
}

// Turns edges: the one two triangles share then joins the points on either side of it instead.
class EdgeTurner {
 public:
  EdgeTurner(const std::vector<Vector3>& points, std::vector<ClothTriangle>& triangles,
             std::size_t most)
      : points_(points), triangles_(triangles), most_(most) {
    for (std::size_t number = 0; number < triangles.size(); ++number) {
      for (std::size_t side = 0; side < 3; ++side) {
        const std::uint32_t from = triangles[number][side];
        const std::uint32_t to = triangles[number][(side + 1) % 3];
        beside_[{from, to}] = number;
        around_[from].insert(to);
        around_[to].insert(from);
      }
    }
  }

  // Until no point has too many edges, or none of theirs can be turned. A turn gives its edge only
  // to points that then still have fewer than the one it takes it from, so this comes to an end.
  void run() {
    const std::vector<std::uint32_t> points = named_by(triangles_);
    bool any = true;
    while (any) {
      any = false;
      for (const std::uint32_t point : points) {
        while (around_[point].size() > most_ && turn_one(point)) {
          any = true;
        }
      }
    }
  }

 private:
  // An edge from `hub` to `rim` and the third points of the triangles on its two sides.
  struct Turn {
    std::uint32_t hub;
    std::uint32_t rim;
    std::uint32_t left;
    std::uint32_t right;
  };

  std::uint32_t third_of(std::size_t number, std::uint32_t a, std::uint32_t b) const {
    const ClothTriangle& triangle = triangles_[number];
    return *std::find_if(triangle.begin(), triangle.end(),
                         [&](std::uint32_t point) { return point != a && point != b; });
  }

  // Turns the edge at the point that makes the shortest new one.
  bool turn_one(std::uint32_t hub) {
    std::optional<Turn> best;
    float shortest = std::numeric_limits<float>::max();
    for (const std::uint32_t rim : around_[hub]) {
      const auto left = beside_.find({hub, rim});
      const auto right = beside_.find({rim, hub});
      if (left == beside_.end() || right == beside_.end()) {
        continue;
      }
      const Turn turn{hub, rim, third_of(left->second, hub, rim),
                      third_of(right->second, hub, rim)};
      const float length = apart(points_[turn.left], points_[turn.right]);
      if (length < shortest && can(turn)) {
        shortest = length;
        best = turn;
      }
    }
    if (best) {
      apply(*best);
    }
    return best.has_value();
  }

  bool can(const Turn& turn) const {
    const auto& of_left = around_.at(turn.left);
    const std::size_t of_hub = around_.at(turn.hub).size();
    if (turn.left == turn.right || of_left.count(turn.right) != 0 || of_left.size() + 1 >= of_hub ||
        around_.at(turn.right).size() + 1 >= of_hub) {
      return false;
    }
    // The four points have to bulge out, or a new triangle would lie on its neighbours.
    const Vector3& hub = points_[turn.hub];
    const Vector3& rim = points_[turn.rim];
    const Vector3& left = points_[turn.left];
    const Vector3& right = points_[turn.right];
    const Vector3 one = across(hub, rim, left);
    const Vector3 other = across(rim, hub, right);
    const Vector3 out = {one[0] + other[0], one[1] + other[1], one[2] + other[2]};
    return dot(across(hub, right, left), out) > 0.0f && dot(across(rim, left, right), out) > 0.0f;
  }

  void apply(const Turn& turn) {
    const std::size_t at_hub = beside_.at({turn.hub, turn.rim});
    const std::size_t at_rim = beside_.at({turn.rim, turn.hub});
    beside_.erase({turn.hub, turn.rim});
    beside_.erase({turn.rim, turn.hub});
    around_[turn.hub].erase(turn.rim);
    around_[turn.rim].erase(turn.hub);
    around_[turn.left].insert(turn.right);
    around_[turn.right].insert(turn.left);
    put(at_hub, {turn.hub, turn.right, turn.left});
    put(at_rim, {turn.rim, turn.left, turn.right});
  }

  void put(std::size_t number, const ClothTriangle& triangle) {
    triangles_[number] = triangle;
    for (std::size_t side = 0; side < 3; ++side) {
      beside_[{triangle[side], triangle[(side + 1) % 3]}] = number;
    }
  }

  const std::vector<Vector3>& points_;
  std::vector<ClothTriangle>& triangles_;
  std::size_t most_;
  // The triangle that runs along an edge that way, and the points each point has an edge with.
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> beside_;
  std::map<std::uint32_t, std::set<std::uint32_t>> around_;
};

}  // namespace

JoinedCloth join_cloth(const std::vector<Vector3>& points,
                       const std::vector<ClothTriangle>& triangles, const ClothLimits& limits) {
  JoinedCloth cloth = Joiner(points, triangles).run(limits.shortest);
  join_close(points, limits.close, cloth);
  drop_misfits(points, cloth.triangles);
  EdgeTurner(points, cloth.triangles, limits.edges).run();
  const std::vector<std::uint32_t> named = named_by(cloth.triangles);
  if (named.empty()) {
    return cloth;
  }
  for (const std::uint32_t point : named_by(triangles)) {
    if (std::binary_search(named.begin(), named.end(), cloth.on[point])) {
      continue;
    }
    cloth.on[point] = *std::min_element(named.begin(), named.end(), [&](auto a, auto b) {
      return apart(points[point], points[a]) < apart(points[point], points[b]);
    });
  }
  return cloth;
}

}  // namespace kcds::runtime::appearance::cut
