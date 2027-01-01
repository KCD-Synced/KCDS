#include "../free_move_steps.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

namespace free_move = kcds::runtime::camera::free_move;

namespace {

bool near(double a, double b) {
  return std::fabs(a - b) < 1e-6;
}

}  // namespace

KCD2S_TEST(free_move, the_back_key_walks_at_once_and_turns_the_player_to_the_camera) {
  free_move::Keys keys;
  *free_move::key_of(keys, "moveback") = true;
  const double view = 30;
  double body = view;
  for (int frame = 0; frame < 30; ++frame) {
    const auto step = free_move::step(keys, view, body, 1.0 / 60);
    KCD2S_CHECK(step.walk);
    KCD2S_CHECK(std::fabs(step.turn) <= free_move::kTurnRate / 60 + 1e-9);
    body += step.turn;
  }
  // Within half a second it faces the camera.
  KCD2S_CHECK(std::fabs(free_move::turn_between(body, view + 180)) < 3);
}

KCD2S_TEST(free_move, the_keys_point_from_the_camera) {
  double way = 0;
  free_move::Keys keys;
  KCD2S_CHECK(!free_move::way_of(keys, way));
  keys.left = true;
  KCD2S_CHECK(free_move::way_of(keys, way) && near(way, 90));
  keys.forward = true;
  KCD2S_CHECK(free_move::way_of(keys, way) && near(way, 45));
  // Opposite keys cancel each other out.
  keys.right = true;
  KCD2S_CHECK(free_move::way_of(keys, way) && near(way, 0));
  keys.back = true;
  KCD2S_CHECK(!free_move::way_of(keys, way));
  KCD2S_CHECK(free_move::key_of(keys, "jump") == nullptr);
}

KCD2S_TEST(free_move, a_standing_player_keeps_still_and_turns_take_the_shorter_way) {
  free_move::Keys keys;
  const auto still = free_move::step(keys, 170, 0, 0.02);
  KCD2S_CHECK(near(still.turn, 0) && !still.walk);
  keys.forward = true;
  const auto turning = free_move::step(keys, 170, 0, 0.02);
  KCD2S_CHECK(turning.walk);
  KCD2S_CHECK(near(turning.turn, free_move::kTurnRate * 0.02));
  KCD2S_CHECK(near(free_move::turn_between(170, -170), 20));
}

KCD2S_TEST(free_move, the_server_says_when_and_a_taken_body_never_moves_freely) {
  using free_move::Allowed;
  using free_move::Fit;
  using free_move::may_move_freely;
  KCD2S_CHECK(may_move_freely(Fit::Free, Allowed::Peace));
  KCD2S_CHECK(!may_move_freely(Fit::Fighting, Allowed::Peace));
  KCD2S_CHECK(may_move_freely(Fit::Fighting, Allowed::Always));
  KCD2S_CHECK(!may_move_freely(Fit::Free, Allowed::Off));
  KCD2S_CHECK(!may_move_freely(Fit::Taken, Allowed::Always));
}

KCD2S_TEST(free_move, beginning_keeps_the_view) {
  using free_move::heading_to_begin;
  const free_move::Left left{-105.7, 74.3};
  // Switched on in the third person: where the game looks, which the body may lag behind.
  KCD2S_CHECK(near(heading_to_begin(std::nullopt, 20), 20));
  // The game took the turn to the camera, or the player turned in the first person.
  KCD2S_CHECK(near(heading_to_begin(left, -105.7), -105.7));
  KCD2S_CHECK(near(heading_to_begin(left, 10), 10));
  // A menu kept the game from turning; its view only swayed.
  KCD2S_CHECK(near(heading_to_begin(left, 75.5), -105.7));
}
