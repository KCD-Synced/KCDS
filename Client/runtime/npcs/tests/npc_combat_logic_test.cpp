#include "../npc_enemy_pairs.hpp"
#include "../npc_health.hpp"
#include "../npc_state_cache.hpp"

#include "kcd2s/testkit.hpp"

#include <string>
#include <vector>

using kcds::runtime::npcs::decode_npc_state_bytes;
using kcds::runtime::npcs::NpcStateCache;
using kcds::runtime::npcs::attack::EnemyPairs;
using kcds::runtime::npcs::health::Body;
using kcds::runtime::npcs::health::clear;
using kcds::runtime::npcs::health::is_attack_intent;
using kcds::runtime::npcs::health::npc_can_retain_lock;
using kcds::runtime::npcs::health::npc_eligible_for_passive_combat;
using kcds::runtime::npcs::health::set_alive;
using kcds::runtime::npcs::health::set_fighting;
using kcds::runtime::npcs::health::track;

namespace {

std::string encode_test_npc_state(std::uint32_t revision, std::uint32_t epoch, std::uint32_t source,
                                  std::uint32_t npc, std::uint64_t seq, std::uint32_t flags,
                                  const std::string& hands) {
  kcd2s::integration::NpcState state;
  state.revision = revision;
  state.epoch = epoch;
  state.source = source;
  state.npc = npc;
  state.sequence = seq;
  state.position = {1.0f, 2.0f, 3.0f};
  state.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
  state.motion_rotation = {0.0f, 0.0f, 0.0f, 1.0f};
  state.motion_flags = flags;
  state.animations = kcd2s::local::encode_animation(kcd2s::local::AnimationState{});
  state.hands = hands;
  const auto bytes = kcd2s::integration::encode_npc_state(state);
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

}  // namespace

KCD2S_TEST(npc_combat_logic, enemy_pairs_tracks_multiple_foes_per_npc) {
  EnemyPairs pairs;
  int bandit_soul = 0;
  int player_a = 0;
  int player_b = 0;
  int player_c = 0;

  pairs.mark(&bandit_soul, &player_a);
  pairs.mark(&bandit_soul, &player_b);
  KCD2S_CHECK_EQ(pairs.foe_count(&bandit_soul), std::size_t(2));
  KCD2S_CHECK(pairs.enemies(&bandit_soul, &player_a));
  KCD2S_CHECK(pairs.enemies(&player_a, &bandit_soul));
  KCD2S_CHECK(pairs.enemies(&bandit_soul, &player_b));
  KCD2S_CHECK(pairs.enemies(&player_b, &bandit_soul));
  KCD2S_CHECK(!pairs.enemies(&bandit_soul, &player_c));
  KCD2S_CHECK(!pairs.enemies(&player_a, &player_b));

  // Unmarking one player keeps the other player hostile.
  pairs.unmark_pair(&bandit_soul, &player_a);
  KCD2S_CHECK_EQ(pairs.foe_count(&bandit_soul), std::size_t(1));
  KCD2S_CHECK(!pairs.enemies(&bandit_soul, &player_a));
  KCD2S_CHECK(pairs.enemies(&bandit_soul, &player_b));

  // Null pointers are ignored safely.
  pairs.mark(nullptr, &player_c);
  pairs.mark(&bandit_soul, nullptr);
  KCD2S_CHECK_EQ(pairs.foe_count(&bandit_soul), std::size_t(1));
  KCD2S_CHECK(!pairs.enemies(nullptr, &player_b));

  // Removing a target removes it across every NPC.
  int other_bandit = 0;
  pairs.mark(&other_bandit, &player_b);
  pairs.unmark_target(&player_b);
  KCD2S_CHECK(!pairs.enemies(&bandit_soul, &player_b));
  KCD2S_CHECK(!pairs.enemies(&other_bandit, &player_b));
  KCD2S_CHECK_EQ(pairs.foe_count(&bandit_soul), std::size_t(0));
  KCD2S_CHECK_EQ(pairs.foe_count(&other_bandit), std::size_t(0));
}

KCD2S_TEST(npc_combat_logic, enemy_pairs_unmark_npc_and_clear) {
  EnemyPairs pairs;
  int bandit_a = 0;
  int bandit_b = 0;
  int player_a = 0;
  int player_b = 0;

  pairs.mark(&bandit_a, &player_a);
  pairs.mark(&bandit_a, &player_b);
  pairs.mark(&bandit_b, &player_a);

  pairs.unmark(&bandit_a);
  KCD2S_CHECK(!pairs.enemies(&bandit_a, &player_a));
  KCD2S_CHECK(!pairs.enemies(&bandit_a, &player_b));
  KCD2S_CHECK(pairs.enemies(&bandit_b, &player_a));

  pairs.clear();
  KCD2S_CHECK(!pairs.enemies(&bandit_b, &player_a));
}

KCD2S_TEST(npc_combat_logic, passive_eligibility_and_lock_retention_rules) {
  Body replica;
  replica.npc = 500;
  replica.simulated = false;
  replica.alive = true;
  replica.fighting = false;

  // Peaceful NPC replica is never passively eligible.
  KCD2S_CHECK(!npc_eligible_for_passive_combat(replica, true, true));

  // Actively fighting, living, targetable, attackable replica is passively eligible.
  replica.fighting = true;
  KCD2S_CHECK(npc_eligible_for_passive_combat(replica, true, true));
  KCD2S_CHECK(!npc_eligible_for_passive_combat(replica, false, true));
  KCD2S_CHECK(!npc_eligible_for_passive_combat(replica, true, false));

  // Dead or simulated NPCs are not passively eligible via the replica shortcut.
  replica.alive = false;
  KCD2S_CHECK(!npc_eligible_for_passive_combat(replica, true, true));
  replica.alive = true;
  replica.simulated = true;
  KCD2S_CHECK(!npc_eligible_for_passive_combat(replica, true, true));

  // Lock retention allows living targetable NPCs and rejects dead or untargetable ones.
  KCD2S_CHECK(npc_can_retain_lock(replica, true));
  KCD2S_CHECK(!npc_can_retain_lock(replica, false));
  replica.alive = false;
  KCD2S_CHECK(!npc_can_retain_lock(replica, true));

  // Intent parser recognizes attack orders only.
  KCD2S_CHECK(is_attack_intent("7|attack|42|melee"));
  KCD2S_CHECK(is_attack_intent("1|attack"));
  KCD2S_CHECK(!is_attack_intent("7|moveTo|1|2|3"));
  KCD2S_CHECK(!is_attack_intent("7|follow|42|jog|2"));
  KCD2S_CHECK(!is_attack_intent(""));
  KCD2S_CHECK(!is_attack_intent("attack"));
}

KCD2S_TEST(npc_combat_logic, health_body_preserves_fighting_and_alive_across_retrack) {
  clear();
  int soul_a = 0;
  int soul_b = 0;
  Body initial;
  initial.npc = 900;
  initial.simulated = false;
  track(10, &soul_a, initial);
  set_fighting(900, true);
  set_alive(900, true);

  auto found = kcds::runtime::npcs::health::body_of_soul(&soul_a);
  KCD2S_CHECK(found.has_value());
  KCD2S_CHECK(found->fighting);
  KCD2S_CHECK(found->alive);

  // Re-tracking with a new soul preserves fighting state.
  track(10, &soul_b, initial);
  found = kcds::runtime::npcs::health::body_of_soul(&soul_b);
  KCD2S_CHECK(found.has_value());
  KCD2S_CHECK(found->fighting);
  KCD2S_CHECK(found->alive);

  set_alive(900, false);
  found = kcds::runtime::npcs::health::body_of_soul(&soul_b);
  KCD2S_CHECK(found.has_value());
  KCD2S_CHECK(!found->alive);

  clear();
}

KCD2S_TEST(npc_combat_logic, zero_copy_decode_and_revision_cache_invalidation) {
  const std::string raw1 =
      encode_test_npc_state(1, 2, 10, 42, 100, kcd2s::integration::kBodyFighting, "broom");
  const std::string raw2 = encode_test_npc_state(1, 2, 10, 42, 101, 0, "bucket");

  kcd2s::integration::NpcState direct;
  KCD2S_CHECK(decode_npc_state_bytes(reinterpret_cast<const std::uint8_t*>(raw1.data()),
                                     raw1.size(), direct));
  KCD2S_CHECK_EQ(direct.sequence, std::uint64_t(100));
  KCD2S_CHECK_EQ(direct.hands, std::string("broom"));
  KCD2S_CHECK((direct.motion_flags & kcd2s::integration::kBodyFighting) != 0);

  NpcStateCache cache;
  KCD2S_CHECK(cache.update(10, 1, 2, 10, raw1));
  KCD2S_CHECK_EQ(cache.state.sequence, std::uint64_t(100));

  // Same entity revision returns cached state without re-decoding the payload.
  KCD2S_CHECK(cache.update(10, 1, 2, 10, raw2));
  KCD2S_CHECK_EQ(cache.state.sequence, std::uint64_t(100));
  KCD2S_CHECK_EQ(cache.state.hands, std::string("broom"));

  // Advancing entity revision re-decodes immediately.
  KCD2S_CHECK(cache.update(11, 1, 2, 10, raw2));
  KCD2S_CHECK_EQ(cache.state.sequence, std::uint64_t(101));
  KCD2S_CHECK_EQ(cache.state.hands, std::string("bucket"));

  // Mismatched epoch rejects the cached payload immediately.
  KCD2S_CHECK(!cache.update(11, 1, 3, 10, raw2));
}
