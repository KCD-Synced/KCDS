#include "../ladder_landing.hpp"

#include <cmath>

#include "kcd2s/testkit.hpp"

namespace landing = kcds::runtime::siege::landing;

namespace {

// A ladder standing upright at (100, 200, 120), 2.75 m of rungs, not turned.
constexpr float kFoot[3] = {100.0f, 200.0f, 120.0f};
constexpr float kTop[3] = {100.0f, 200.0f, 122.75f};
constexpr float kUnturned[4] = {0.0f, 0.0f, 0.0f, 1.0f};

bool near(float a, float b) {
  return std::fabs(a - b) < 1e-4f;
}

}  // namespace

KCD2S_TEST(ladder_landing, only_a_player_on_that_ladder_is_watched) {
  const float on_it[3] = {100.0f, 200.4f, 121.0f};
  KCD2S_CHECK(landing::watch(on_it, true, kFoot, kTop, kUnturned, 5.0).active);
  // Beside it but not climbing, or climbing another ladder 3 m away.
  KCD2S_CHECK(!landing::watch(on_it, false, kFoot, kTop, kUnturned, 5.0).active);
  const float other[3] = {103.0f, 200.0f, 121.0f};
  KCD2S_CHECK(!landing::watch(other, true, kFoot, kTop, kUnturned, 5.0).active);
  KCD2S_CHECK(!landing::watch(nullptr, true, kFoot, kTop, kUnturned, 5.0).active);
}

KCD2S_TEST(ladder_landing, the_spot_is_in_front_of_the_foot_on_the_ground) {
  const float on_it[3] = {100.0f, 200.4f, 122.0f};
  const landing::Watch plain = landing::watch(on_it, true, kFoot, kTop, kUnturned, 0.0);
  KCD2S_CHECK(near(plain.spot[0], 100.0f));
  KCD2S_CHECK(near(plain.spot[1], 200.0f + landing::kInFront));
  KCD2S_CHECK(near(plain.spot[2], 120.0f));
  // Turned a quarter about z: its front (+y) points to -x.
  const float half = std::sqrt(0.5f);
  const float turned[4] = {0.0f, 0.0f, half, half};
  const landing::Watch quarter = landing::watch(on_it, true, kFoot, kTop, turned, 0.0);
  KCD2S_CHECK(near(quarter.spot[0], 100.0f - landing::kInFront));
  KCD2S_CHECK(near(quarter.spot[1], 200.0f));
  KCD2S_CHECK(near(quarter.spot[2], 120.0f));
}

KCD2S_TEST(ladder_landing, a_player_left_at_the_origin_lands_at_the_foot) {
  const float on_it[3] = {100.0f, 200.4f, 121.0f};
  const landing::Watch w = landing::watch(on_it, true, kFoot, kTop, kUnturned, 10.0);
  // The frame of the removal: still where they were.
  KCD2S_CHECK(landing::judge(w, on_it, 10.0) == landing::Verdict::Wait);
  const float origin[3] = {0.0f, 0.0f, 0.0f};
  KCD2S_CHECK(landing::judge(w, origin, 10.1) == landing::Verdict::Land);
  // Fallen far under the ladder.
  const float under[3] = {100.0f, 200.0f, 60.0f};
  KCD2S_CHECK(landing::judge(w, under, 10.1) == landing::Verdict::Land);
}

KCD2S_TEST(ladder_landing, a_player_put_down_elsewhere_stays) {
  const float on_it[3] = {100.0f, 200.4f, 121.0f};
  const landing::Watch w = landing::watch(on_it, true, kFoot, kTop, kUnturned, 10.0);
  // Thrown off beside the ladder by a push, or over the top.
  const float beside[3] = {100.5f, 202.0f, 120.0f};
  KCD2S_CHECK(landing::judge(w, beside, 10.5) == landing::Verdict::Wait);
  const float over[3] = {100.0f, 199.0f, 122.8f};
  KCD2S_CHECK(landing::judge(w, over, 10.5) == landing::Verdict::Wait);
  // A script teleported them away meanwhile.
  const float elsewhere[3] = {800.0f, 900.0f, 130.0f};
  KCD2S_CHECK(landing::judge(w, elsewhere, 10.5) == landing::Verdict::Wait);
  // The watch ends.
  KCD2S_CHECK(landing::judge(w, beside, 12.5) == landing::Verdict::Done);
  KCD2S_CHECK(landing::judge(landing::Watch{}, nullptr, 0.0) == landing::Verdict::Done);
}
