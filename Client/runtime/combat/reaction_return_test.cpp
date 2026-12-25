#include "reaction_return.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::combat::OwnerLayer;
using kcds::runtime::combat::ReactionMark;
using kcds::runtime::combat::returns_to_owner;

namespace {

// The owner's looped hold on an overlay layer, already applied on the replica.
OwnerLayer held_pose() {
  OwnerLayer owner;
  owner.sequence = 40;
  owner.clip = 9100;
  owner.flags = 0x102;
  owner.applied = 40;
  return owner;
}

ReactionMark stopped() {
  ReactionMark mark;
  mark.stopped = true;
  return mark;
}

ReactionMark started(int clip) {
  ReactionMark mark;
  mark.clip = clip;
  return mark;
}

}  // namespace

KCD2S_TEST(reaction_return, a_held_pose_the_game_stopped_goes_back_to_the_owner) {
  KCD2S_CHECK(returns_to_owner(3, stopped(), held_pose()));
  // A pose holding its last key is held too.
  OwnerLayer last_key = held_pose();
  last_key.flags = 0x104;
  KCD2S_CHECK(returns_to_owner(3, stopped(), last_key));
}

KCD2S_TEST(reaction_return, a_stopped_one_shot_or_an_empty_owner_layer_stays_with_the_game) {
  OwnerLayer one_shot = held_pose();
  one_shot.flags = 0x100;
  KCD2S_CHECK(!returns_to_owner(3, stopped(), one_shot));
  OwnerLayer empty = held_pose();
  empty.clip = -1;
  KCD2S_CHECK(!returns_to_owner(3, stopped(), empty));
}

KCD2S_TEST(reaction_return, a_clip_the_game_started_goes_back_unless_it_is_the_owners_own) {
  KCD2S_CHECK(returns_to_owner(3, started(4829), held_pose()));
  KCD2S_CHECK(!returns_to_owner(3, started(9100), held_pose()));
  // A started reaction clip goes back whatever the owner's flags (as before).
  OwnerLayer one_shot = held_pose();
  one_shot.flags = 0;
  KCD2S_CHECK(returns_to_owner(3, started(4829), one_shot));
}

KCD2S_TEST(reaction_return, the_base_layer_and_undriven_layers_stay_with_the_game) {
  KCD2S_CHECK(!returns_to_owner(0, stopped(), held_pose()));
  KCD2S_CHECK(!returns_to_owner(0, started(4829), held_pose()));
  KCD2S_CHECK(!returns_to_owner(16, stopped(), held_pose()));
  OwnerLayer undriven = held_pose();
  undriven.sequence = 0;
  KCD2S_CHECK(!returns_to_owner(3, stopped(), undriven));
  OwnerLayer unapplied = held_pose();
  unapplied.applied = 0;
  KCD2S_CHECK(!returns_to_owner(3, stopped(), unapplied));
}

KCD2S_TEST(reaction_return, a_layer_the_game_left_alone_stays) {
  KCD2S_CHECK(!returns_to_owner(3, ReactionMark{}, held_pose()));
}
