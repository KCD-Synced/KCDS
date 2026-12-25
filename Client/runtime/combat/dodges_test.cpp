#include "dodges.hpp"

#include <cmath>
#include <limits>

#include "kcd2s/integration/combat.hpp"
#include "kcd2s/testkit.hpp"

using kcds::runtime::combat::answer_contact;
using kcds::runtime::combat::dodge_degrees;
using kcds::runtime::combat::dodge_vector;
using kcds::runtime::combat::dodge_wait_ms;
using kcds::runtime::combat::DodgeAnswer;
using kcds::runtime::combat::DodgeVector;
using kcds::runtime::combat::kDefaultReplicaDelayMs;
using kcds::runtime::combat::smoothed_round_trip_ms;

namespace {

bool near(float a, float b) {
  return std::fabs(a - b) < 0.01f;
}

}  // namespace

KCD2S_TEST(dodges, the_movement_keys_give_the_direction_the_request_dodges_in) {
  const DodgeVector none{};
  // The key vectors the combat input adds up (..).
  KCD2S_CHECK(near(*dodge_degrees({1, 0}, none), 0.0f));
  KCD2S_CHECK(near(*dodge_degrees({0, 1}, none), 90.0f));
  KCD2S_CHECK(near(*dodge_degrees({-1, 0}, none), 180.0f));
  KCD2S_CHECK(near(*dodge_degrees({0, -1}, none), -90.0f));
  // Left and back held together.
  KCD2S_CHECK(near(*dodge_degrees({-1, -1}, none), -135.0f));
  // Without a key the request takes its second vector, and without either it makes no dodge.
  KCD2S_CHECK(near(*dodge_degrees(none, {0.0f, -0.5f}), -90.0f));
  KCD2S_CHECK(!dodge_degrees(none, none));
  // Left and right together cancel out, as in the game.
  KCD2S_CHECK(!dodge_degrees({0, 0}, none));
  const float nan = std::numeric_limits<float>::quiet_NaN();
  KCD2S_CHECK(near(*dodge_degrees({nan, 1}, {1, 0}), 0.0f));
}

KCD2S_TEST(dodges, every_direction_the_request_takes_can_be_relayed) {
  using kcd2s::integration::CombatAction;
  using kcd2s::integration::valid_combat_action;
  // A straight left is a half turn (pi times the float conversion may round past 180 degrees
  // without the clamp), and -180 after a negative zero.
  const DodgeVector directions[] = {
      {-1, 0}, {-1, -0.0f}, {1, 0}, {0, 1}, {0, -1}, {-1, -1}, {0.3f, -0.95f},
  };
  for (const DodgeVector& keys : directions) {
    const auto degrees = dodge_degrees(keys, {});
    KCD2S_CHECK(degrees.has_value());
    if (degrees) {
      KCD2S_CHECK(valid_combat_action({CombatAction::Dodge, 1, *degrees}));
    }
  }
}

KCD2S_TEST(dodges, a_relayed_direction_is_the_unit_vector_of_its_keys) {
  for (const DodgeVector keys : {DodgeVector{1, 0}, DodgeVector{0, 1}, DodgeVector{-1, 0},
                                 DodgeVector{0, -1}, DodgeVector{-1, 1}}) {
    const DodgeVector unit = dodge_vector(*dodge_degrees(keys, {}));
    const float length = std::sqrt(keys.x * keys.x + keys.y * keys.y);
    KCD2S_CHECK(near(unit.x, keys.x / length));
    KCD2S_CHECK(near(unit.y, keys.y / length));
  }
}

KCD2S_TEST(dodges, the_dodge_wait_tracks_travel_and_replica_delay_within_limits) {
  KCD2S_CHECK_EQ(dodge_wait_ms(0, 0), 40u);
  KCD2S_CHECK_EQ(dodge_wait_ms(5, 10), 40u);
  KCD2S_CHECK_EQ(dodge_wait_ms(0, kDefaultReplicaDelayMs), 70u);
  KCD2S_CHECK_EQ(dodge_wait_ms(20, 25), 65u);
  KCD2S_CHECK_EQ(dodge_wait_ms(20, kDefaultReplicaDelayMs), 90u);
  KCD2S_CHECK_EQ(dodge_wait_ms(59, kDefaultReplicaDelayMs), 129u);
  KCD2S_CHECK_EQ(dodge_wait_ms(60, kDefaultReplicaDelayMs), 130u);
  KCD2S_CHECK_EQ(dodge_wait_ms(100, kDefaultReplicaDelayMs), 130u);
  KCD2S_CHECK_EQ(dodge_wait_ms(std::numeric_limits<std::uint64_t>::max(), 0), 130u);
}

KCD2S_TEST(dodges, an_open_window_waits_only_until_the_contact_deadline) {
  KCD2S_CHECK(answer_contact(1000, 1000, 0, 0) == DodgeAnswer::Take);
  KCD2S_CHECK(answer_contact(1000, 1000, 0, 1) == DodgeAnswer::Wait);
  KCD2S_CHECK(answer_contact(1129, 1000, 0, 1) == DodgeAnswer::Wait);
  KCD2S_CHECK(answer_contact(1130, 1000, 0, 1) == DodgeAnswer::Take);

  const auto wait_ms = dodge_wait_ms(20, kDefaultReplicaDelayMs);
  KCD2S_CHECK(answer_contact(1089, 1000, 0, 1, wait_ms) == DodgeAnswer::Wait);
  KCD2S_CHECK(answer_contact(1090, 1000, 0, 1, wait_ms) == DodgeAnswer::Take);
  KCD2S_CHECK(answer_contact(1000, 1000, 0, 1, 0) == DodgeAnswer::Take);
}

KCD2S_TEST(dodges, a_slot_dodge_on_the_dodgers_screen_takes_the_relayed_blow_out) {
  KCD2S_CHECK(answer_contact(1150, 1000, 1120, 0) == DodgeAnswer::Dodged);
  KCD2S_CHECK(answer_contact(1000, 1000, 600, 0) == DodgeAnswer::Dodged);
  KCD2S_CHECK(answer_contact(1000, 1000, 599, 0) == DodgeAnswer::Take);
}

KCD2S_TEST(dodges, early_release_skips_the_wait_but_honours_a_slot_dodge) {
  KCD2S_CHECK(answer_contact(1000, 1000, 0, 2, 90, true) == DodgeAnswer::Take);
  KCD2S_CHECK(answer_contact(1040, 1000, 0, 1, 90, true) == DodgeAnswer::Take);
  KCD2S_CHECK(answer_contact(1000, 1000, 599, 1, 90, true) == DodgeAnswer::Take);
  KCD2S_CHECK(answer_contact(1000, 1000, 1001, 1, 90, true) == DodgeAnswer::Take);
  KCD2S_CHECK(answer_contact(1000, 1000, 600, 1, 90, true) == DodgeAnswer::Dodged);
  KCD2S_CHECK(answer_contact(1040, 1000, 1030, 1, 90, true) == DodgeAnswer::Dodged);
}

KCD2S_TEST(dodges, smoothed_round_trip_clamps_converges_and_limits_outliers) {
  // Samples are clamped to [30, 200] before smoothing.
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(80, 0), 68u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(80, 10000), 110u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(0, 0), 30u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(10000, 10000), 200u);

  // Single 200 ms outlier only moves the 80 ms estimate by a quarter of the gap.
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(80, 200), 110u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(110, 80), 103u);

  // Rounding near the 30 ms and 200 ms boundaries reaches the exact bounds.
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(31, 30), 31u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(32, 30), 32u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(199, 200), 199u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(198, 200), 199u);
  KCD2S_CHECK_EQ(smoothed_round_trip_ms(197, 200), 198u);

  // Repeated samples converge cleanly from the 80 ms initial estimate.
  std::uint64_t rtt = 80;
  for (int i = 0; i < 16; ++i) {
    rtt = smoothed_round_trip_ms(rtt, 160);
  }
  KCD2S_CHECK(rtt >= 158u && rtt <= 160u);
}
