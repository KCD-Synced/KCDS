#include "npc_route.hpp"

#include <cmath>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::npcs::route;

bool same(float a, float b) {
  return std::fabs(a - b) < 0.001f;
}

}  // namespace

KCD2S_TEST(npc_route, a_straight_way_is_walked_in_legs_no_longer_than_the_most) {
  // Issue 10: a 28 m straight way in an open village is given in legs of at most 5 m.
  const std::vector<Point> path{{0, 0, 0}, {28, 0, 0}};
  const auto legs = legs_of(path);
  KCD2S_CHECK(legs.size() == 6);
  for (std::size_t at = 0; at < legs.size(); ++at) {
    const Point& from = at == 0 ? path[0] : legs[at - 1];
    KCD2S_CHECK(ground_distance(from, legs[at]) <= kLegMost + 0.001f);
  }
  KCD2S_CHECK(same(legs.back().x, 28) && same(legs.back().y, 0));
  KCD2S_CHECK(legs_of({{0, 0, 0}, {4, 0, 0}}).size() == 1);
}

KCD2S_TEST(npc_route, every_corner_ends_a_leg_so_no_leg_bends) {
  // A way around a fence of many short corners: the game is never given a leg that rounds one
  // (given a 12 m leg bending round a fence, the body stood still).
  std::vector<Point> path{{0, 0, 0}};
  for (int corner = 1; corner <= 36; ++corner) {
    path.push_back(Point{float(corner) * 2.0f, float(corner % 2), 0});
  }
  const auto legs = legs_of(path);
  KCD2S_CHECK(legs.size() == 36);
  for (std::size_t at = 0; at < legs.size(); ++at) {
    KCD2S_CHECK(same(legs[at].x, path[at + 1].x) && same(legs[at].y, path[at + 1].y));
  }
}

KCD2S_TEST(npc_route, an_802_corner_route_keeps_every_leg_and_recognizes_a_cutoff) {
  Planned path;
  path.reaches = true;
  for (int corner = 0; corner < 802; ++corner) {
    path.points.push_back(Point{float(corner) * 2.0f, float(corner % 2), 0});
  }
  const Point goal = path.points.back();
  KCD2S_CHECK(plan_of(path, goal, 1.0f) == Plan::Legs);
  const auto legs = legs_of(path.points);
  KCD2S_CHECK_EQ(legs.size(), 801u);
  for (std::size_t at = 0; at < legs.size(); ++at) {
    KCD2S_CHECK(same(legs[at].x, path.points.at(at + 1).x));
    KCD2S_CHECK(same(legs[at].y, path.points.at(at + 1).y));
  }

  path.complete = false;
  path.reaches = false;
  path.points.pop_back();
  KCD2S_CHECK(plan_of(path, goal, 1.0f) == Plan::Short);
}

KCD2S_TEST(npc_route, a_long_stretch_after_a_corner_is_cut_and_the_corners_kept) {
  const std::vector<Point> path{{0, 0, 10}, {3, 0, 10}, {3, 20, 12}, {1, 20, 12}};
  const auto legs = legs_of(path);
  // 3 m, then 20.1 m in five pieces, then 2 m.
  KCD2S_CHECK(legs.size() == 7);
  KCD2S_CHECK(same(legs[0].x, 3) && same(legs[0].y, 0));
  KCD2S_CHECK(same(legs[1].x, 3) && same(legs[1].y, 4) && same(legs[1].z, 10.4f));
  KCD2S_CHECK(same(legs[5].x, 3) && same(legs[5].y, 20));
  KCD2S_CHECK(same(legs[6].x, 1) && same(legs[6].y, 20));
}

KCD2S_TEST(npc_route, a_jog_and_a_run_are_handed_the_next_leg_further_out) {
  KCD2S_CHECK(same(handover_for(1), kHandover));
  KCD2S_CHECK(handover_for(2) > handover_for(1));
  KCD2S_CHECK(handover_for(3) > handover_for(2));
  const std::vector<Point> legs{{10, 0, 0}, {20, 0, 0}};
  KCD2S_CHECK(!hand_over(legs, 0, {7.6f, 0, 0}, handover_for(1)));
  KCD2S_CHECK(hand_over(legs, 0, {7.6f, 0, 0}, handover_for(2)));
}

KCD2S_TEST(npc_route, a_path_of_only_its_start_gives_one_leg_there) {
  const auto legs = legs_of({{5, 5, 1}});
  KCD2S_CHECK(legs.size() == 1);
  KCD2S_CHECK(same(legs[0].x, 5));
  KCD2S_CHECK(legs_of({}).empty());
}

KCD2S_TEST(npc_route, a_way_short_of_the_goal_is_walked_and_ends_blocked) {
  const Point goal{20, 0, 0};
  Planned reaches{true, true, {{0, 0, 0}, {20, 0, 0}}};
  KCD2S_CHECK(plan_of(reaches, goal, 1.5f) == Plan::Legs);
  // The way ends on the polygon nearest the goal, 6.8 m short (a stall beside the ground): still
  // walked to its end, which is then reported blocked.
  Planned stall{false, true, {{0, 0, 0}, {13.2f, 0, 0}}};
  KCD2S_CHECK(plan_of(stall, goal, 1.5f) == Plan::Short);
  // Ending beside the goal, within the order's radius or kNearEnough: walked and reached.
  Planned beside{false, true, {{0, 0, 0}, {18.8f, 0, 0}}};
  KCD2S_CHECK(plan_of(beside, goal, 1.5f) == Plan::Legs);
  Planned within_radius{false, true, {{0, 0, 0}, {17, 0, 0}}};
  KCD2S_CHECK(plan_of(within_radius, goal, 1.5f) == Plan::Short);
  KCD2S_CHECK(plan_of(within_radius, goal, 3.5f) == Plan::Legs);
  // Beside it on the ground but a floor below: short.
  Planned below{false, true, {{0, 0, 0}, {20, 0, -4}}};
  KCD2S_CHECK(plan_of(below, goal, 1.5f) == Plan::Short);
  KCD2S_CHECK(!at_goal({20, 0, -4}, goal, 1.5f));
}

KCD2S_TEST(npc_route, a_way_that_does_not_leave_the_start_keeps_the_body_there) {
  // Seen in game: one corner, 0 m, not reaching, the goal 21.7 m off. Walked as a leg it was
  // reported reached at once; handed to the game, the body walked 30.8 -> 47.8 m away.
  const Point goal{1607.45f, 1565.40f, 77.66f};
  Planned stuck{false, true, {{1619.55f, 1547.29f, 78.61f}}};
  KCD2S_CHECK(plan_of(stuck, goal, 1.5f) == Plan::Stay);
  // Behind a fence, the search out of nodes, still at its start.
  Planned fenced{false, false, {{1609.9f, 1547.2f, 78.6f}}};
  KCD2S_CHECK(plan_of(fenced, Point{1634.9f, 1529.18f, 78.64f}, 1.5f) == Plan::Stay);
  Planned zero{true, true, {{0, 0, 0}, {0.01f, 0, 0}}};
  KCD2S_CHECK(plan_of(zero, Point{20, 0, 0}, 1.5f) == Plan::Stay);
  KCD2S_CHECK(plan_of(Planned{}, Point{20, 0, 0}, 1.5f) == Plan::Stay);
  // A cut-off search that made progress: walked to its end, which ends blocked.
  Planned cut{false, false, {{0, 0, 0}, {8, 3, 0}}};
  KCD2S_CHECK(plan_of(cut, Point{20, 0, 0}, 1.5f) == Plan::Short);
  // Already standing at the goal: one leg there.
  Planned here{true, true, {{20, 0, 0}}};
  KCD2S_CHECK(plan_of(here, Point{20.5f, 0, 0}, 1.5f) == Plan::Legs);
}

KCD2S_TEST(npc_route, legs_are_handed_over_near_their_end_but_never_past_the_last) {
  const std::vector<Point> legs{{5, 0, 0}, {10, 0, 0}};
  KCD2S_CHECK(!hand_over(legs, 0, {2, 0, 0}));
  KCD2S_CHECK(hand_over(legs, 0, {3.6f, 0, 0}));
  KCD2S_CHECK(!hand_over(legs, 1, {10, 0, 0}));
}

KCD2S_TEST(npc_route, a_walk_starts_with_the_first_leg_not_beside_the_body) {
  const std::vector<Point> legs{{1, 0, 0}, {1, 5, 0}, {1, 9, 0}};
  KCD2S_CHECK(first_leg(legs, {0, 0, 0}) == 1);
  KCD2S_CHECK(first_leg(legs, {-5, 0, 0}) == 0);
  KCD2S_CHECK(first_leg({{1, 0, 0}, {1, 1, 0}}, {1, 0.5f, 0}) == 1);
}
