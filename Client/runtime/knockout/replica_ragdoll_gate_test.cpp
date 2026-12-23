#include "replica_ragdoll_gate.hpp"

#include "kcd2s/testkit.hpp"

namespace {
using kcds::runtime::knockout::replica_ragdoll_push;
using kcds::runtime::knockout::ReplicaRagdollPush;
using kcds::runtime::knockout::StrayFall;
}  // namespace

KCD2S_TEST(replica_ragdoll_gate, owner_not_down_keeps_the_action_off_whatever_else_holds) {
  KCD2S_CHECK(replica_ragdoll_push(false, false, false) == ReplicaRagdollPush::OwnerStanding);
  KCD2S_CHECK(replica_ragdoll_push(false, true, false) == ReplicaRagdollPush::OwnerStanding);
  KCD2S_CHECK(replica_ragdoll_push(false, false, true) == ReplicaRagdollPush::OwnerStanding);
}

KCD2S_TEST(replica_ragdoll_gate, knocked_out_or_fainted_owner_lets_the_game_lay_the_body_down) {
  KCD2S_CHECK(replica_ragdoll_push(true, false, false) == ReplicaRagdollPush::LaidByGame);
  KCD2S_CHECK(replica_ragdoll_push(true, true, false) == ReplicaRagdollPush::LaidByGame);
  // A faint is laid down by the game even while a carry puts the body down.
  KCD2S_CHECK(replica_ragdoll_push(true, true, true) == ReplicaRagdollPush::LaidByGame);
  KCD2S_CHECK(replica_ragdoll_push(true, false, true) == ReplicaRagdollPush::PutDown);
}

KCD2S_TEST(replica_ragdoll_gate, stray_fall_wakes_once_after_the_wait_with_the_owner_standing) {
  StrayFall fall;
  KCD2S_CHECK(!fall.update(1000, true, true, false));
  KCD2S_CHECK(!fall.update(1000 + StrayFall::kWaitMs - 1, true, true, false));
  KCD2S_CHECK(fall.update(1000 + StrayFall::kWaitMs, true, true, false));
  // The next wait starts again.
  KCD2S_CHECK(!fall.update(1000 + StrayFall::kWaitMs + 1, true, true, false));
}

KCD2S_TEST(replica_ragdoll_gate, stray_fall_wait_restarts_on_a_knockout_report_or_a_standing_body) {
  StrayFall fall;
  KCD2S_CHECK(!fall.update(0, true, true, false));
  // The owner's knock-out arrives: that lifecycle is the owner's.
  KCD2S_CHECK(!fall.update(1000, false, true, false));
  KCD2S_CHECK(!fall.update(2000, true, true, false));
  KCD2S_CHECK(!fall.update(3000, true, true, true));
  KCD2S_CHECK(!fall.update(3100, true, true, false));
  KCD2S_CHECK(!fall.update(4000, true, false, false));
  KCD2S_CHECK(!fall.update(4100, true, true, false));
  KCD2S_CHECK(!fall.update(4100 + StrayFall::kWaitMs - 1, true, true, false));
  KCD2S_CHECK(fall.update(4100 + StrayFall::kWaitMs, true, true, false));
  fall.clear();
  KCD2S_CHECK(!fall.update(9000, true, true, false));
}
