#include "collision_source.hpp"

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::combat;

KCD2S_TEST(collision_source, the_horse_the_game_named_wins) {
  KCD2S_CHECK(collision_horse(12, 13, {{14, 0.5f}}) == 12);
}

KCD2S_TEST(collision_source, a_named_rider_gives_the_horse_under_them) {
  KCD2S_CHECK(collision_horse(0, 13, {{14, 0.5f}}) == 13);
}

KCD2S_TEST(collision_source, unnamed_takes_the_nearest_horse_in_reach) {
  KCD2S_CHECK(collision_horse(0, 0, {{14, 3.0f}, {15, 1.2f}, {16, 2.0f}}) == 15);
  KCD2S_CHECK(collision_horse(0, 0, {{14, kCollisionHorseRadius}}) == 14);
}

KCD2S_TEST(collision_source, none_in_reach_names_no_horse) {
  KCD2S_CHECK(collision_horse(0, 0, {}) == 0);
  KCD2S_CHECK(collision_horse(0, 0, {{14, kCollisionHorseRadius + 0.1f}}) == 0);
  KCD2S_CHECK(collision_horse(0, 0, {{0, 0.1f}}) == 0);
}

KCD2S_TEST(collision_source, a_tramples_scripted_damage_is_the_horses) {
  KCD2S_CHECK(is_trample_harm(kScriptedReason, 0));
  KCD2S_CHECK(is_trample_harm(kScriptedReason, std::int64_t(kTrampleHarmMs)));
  KCD2S_CHECK(!is_trample_harm(kScriptedReason, std::int64_t(kTrampleHarmMs) + 1));
  KCD2S_CHECK(!is_trample_harm(kScriptedReason, -1));
  KCD2S_CHECK(!is_trample_harm(kCollisionReason, 0));
}

}  // namespace
