// The way a native NPC body walks to a moveTo's goal (KCDS issue 10): KCDS plans the path on the
// game's navmesh itself (world/navmesh_paths) and gives the game's movement task one short leg of
// it at a time.
//
// Given the whole goal at once, the game's own path planning sent some bodies off on a way that
// led away from the goal (straight on, the goal falling further behind, until the walk stalled
// and was reported blocked), while short walks of a few metres arrived. A goal the navmesh does
// not quite reach from the body (a table, a stall, a door beside the walkable ground) is walked to
// where the way ends nearest it, and the walk ends blocked unless that end lies within the order's
// radius. A way that does not leave the start while the goal is away (a fenced yard, a search
// that ran out) keeps the body where it stands and ends blocked at once: handed to the game, its
// planning walked the body away from the goal, the issue itself.
//
// Pure: no game calls, so it is tested on its own (npc_route_test.cpp).
#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace kcds::runtime::npcs::route {

struct Point {
  float x = 0;
  float y = 0;
  float z = 0;
};

// The longest leg the game's movement task is given, on a straight stretch of the way. Every leg
// ends at a corner of KCDS's way, so the game is never handed a leg that bends: given one that
// rounded a fence, it stopped and stood (issue 10 retest). Straight legs of 12 m stalled at the
// same fence too, legs of 5 m walked it to the goal.
constexpr float kLegMost = 5.0f;
// A leg is handed over to the next while the body is this far (on the ground) from its end, so it
// walks on without stopping at each one: further at a jog and a run (handover_for).
constexpr float kHandover = 1.5f;
// How much further than kHandover from its leg's end a body may stand when the game reports that
// leg reached (its own arrival is looser than the end point).
constexpr float kLegEndSlack = 1.0f;
// A path that ends short of an unreachable goal is still walked when its end is within the order's
// radius of the goal, or this far, and no further up or down than kNearHeight.
constexpr float kNearEnough = 1.5f;
constexpr float kNearHeight = 2.5f;

inline float ground_distance(const Point& a, const Point& b) {
  return std::hypot(b.x - a.x, b.y - a.y);
}

// What a planned path means for the walk.
enum class Plan {
  // Walk the legs (the path reaches the goal, or ends near enough to it).
  Legs,
  // Walk the legs to the way's end, short of the goal: the walk then ends blocked.
  Short,
  // No way from here: the body stays and the walk ends blocked at once.
  Stay,
};

// The path KCDS planned: `reaches` as navmesh_paths says, `complete` false when the search ran out
// of room (then it says nothing about the goal), and its points (the corners, start first).
struct Planned {
  bool reaches = false;
  bool complete = true;
  std::vector<Point> points;
};

// Whether `end` counts as at `goal` for an order of `radius` (at least kNearEnough).
inline bool at_goal(const Point& end, const Point& goal, float radius) {
  const float close_enough = radius > kNearEnough ? radius : kNearEnough;
  return ground_distance(end, goal) <= close_enough && std::fabs(end.z - goal.z) <= kNearHeight;
}

// The length of a way on the ground.
inline float length_of(const std::vector<Point>& points) {
  float length = 0;
  for (std::size_t at = 1; at < points.size(); ++at) {
    length += ground_distance(points[at - 1], points[at]);
  }
  return length;
}

// How long a way must be to count as leaving its start.
constexpr float kLeastWay = 0.1f;

inline Plan plan_of(const Planned& path, const Point& goal, float radius) {
  if (path.points.empty()) {
    return Plan::Stay;
  }
  const Point& end = path.points.back();
  if (at_goal(end, goal, radius)) {
    return Plan::Legs;
  }
  // A way that does not leave its start while the goal is away (seen: one corner, 0 m, the goal
  // 21.7 m off behind a fence): walked, it was reported reached at once; handed to the game, the
  // body walked away from the goal.
  if (path.points.size() < 2 || length_of(path.points) < kLeastWay) {
    return Plan::Stay;
  }
  // A cut-off search's way, though it leads on, ends short of the goal too.
  return path.reaches && path.complete ? Plan::Legs : Plan::Short;
}

// The leg ends of a path: every corner after the start, each straight stretch longer than kLegMost
// cut into equal legs no longer than it. The last end is the path's (the goal when it reaches it).
inline std::vector<Point> legs_of(const std::vector<Point>& points) {
  std::vector<Point> legs;
  for (std::size_t at = 1; at < points.size(); ++at) {
    const Point& from = points[at - 1];
    const Point& to = points[at];
    const float length = std::hypot(ground_distance(from, to), to.z - from.z);
    const int pieces = length > kLegMost ? int(std::ceil(length / kLegMost)) : 1;
    for (int piece = 1; piece <= pieces; ++piece) {
      const float part = float(piece) / float(pieces);
      legs.push_back(Point{from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part,
                           from.z + (to.z - from.z) * part});
    }
  }
  // A path of only its start (the body already stands at the goal).
  if (legs.empty() && !points.empty()) {
    legs.push_back(points.back());
  }
  return legs;
}

// How far from its leg's end the body is handed the next, by the order's pace (1 walk, 2 jog,
// 3 run): about the ground it covers while the game starts the new walk.
inline float handover_for(int speed) {
  return speed >= 3 ? 3.5f : speed == 2 ? 2.5f : kHandover;
}

// The leg a walk from `here` starts with: the first whose end is further than `handover`, so the
// body is not handed a new walk while it still turns onto its way; the last when none is.
inline std::size_t first_leg(const std::vector<Point>& legs, const Point& here,
                             float handover = kHandover) {
  std::size_t at = 0;
  while (at + 1 < legs.size() && ground_distance(here, legs[at]) <= handover) {
    ++at;
  }
  return at;
}

// Whether the body at `here`, walking to leg `at` of `legs`, goes on to the next leg now.
inline bool hand_over(const std::vector<Point>& legs, std::size_t at, const Point& here,
                      float handover = kHandover) {
  return at + 1 < legs.size() && ground_distance(here, legs[at]) <= handover;
}

}  // namespace kcds::runtime::npcs::route
