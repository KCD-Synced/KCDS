#include "../first_person_group.hpp"

#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::runtime::appearance::first_person_head::FirstPersonGroup;
using kcds::runtime::appearance::first_person_head::GroupTurn;
using kcds::runtime::appearance::first_person_head::kSettledFrames;

namespace {

int first_actor = 0;
int second_actor = 0;
int old_face = 0;
int old_hair = 0;
int new_face = 0;
const std::vector<void*> old_parts{&old_face, &old_hair};
const std::vector<void*> new_parts{&new_face};
const std::vector<void*> no_parts;

// Whether the group is left alone in the frames a body needs to count as finished.
bool waits(FirstPersonGroup& group, void* actor, const std::vector<void*>& parts,
           bool head_hidden) {
  for (int frame = 0; frame < kSettledFrames; ++frame) {
    if (group.next(actor, parts, true, head_hidden) != GroupTurn::None) {
      return false;
    }
  }
  return true;
}

}  // namespace

KCD2S_TEST(first_person_group, turns_at_once_on_a_finished_body) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, true));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, true) == GroupTurn::None);
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::None);
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, true) == GroupTurn::On);
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, true) == GroupTurn::None);
}

KCD2S_TEST(first_person_group, turns_off_again_for_the_head_parts_of_a_rebuilt_body) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, false));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  KCD2S_CHECK(waits(group, &first_actor, new_parts, false));
  KCD2S_CHECK(group.next(&first_actor, new_parts, true, false) == GroupTurn::Off);
  KCD2S_CHECK(waits(group, &first_actor, new_parts, false));
  KCD2S_CHECK(group.next(&first_actor, new_parts, true, false) == GroupTurn::None);
}

KCD2S_TEST(first_person_group, leaves_a_body_without_a_head_alone) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, false));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  // The place of a missing head is not known, which counts as a camera at the head.
  KCD2S_CHECK(waits(group, &first_actor, no_parts, true));
  KCD2S_CHECK(group.next(&first_actor, no_parts, true, true) == GroupTurn::None);
  KCD2S_CHECK(waits(group, &first_actor, new_parts, false));
  KCD2S_CHECK(group.next(&first_actor, new_parts, true, false) == GroupTurn::Off);
}

KCD2S_TEST(first_person_group, takes_parts_made_by_the_turn_itself_for_the_same_body) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, false));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  group.turned_off(new_parts);
  KCD2S_CHECK(waits(group, &first_actor, new_parts, false));
  KCD2S_CHECK(group.next(&first_actor, new_parts, true, false) == GroupTurn::None);
}

KCD2S_TEST(first_person_group, turns_on_for_a_camera_that_returned_during_the_rebuild) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, false));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  KCD2S_CHECK(waits(group, &first_actor, new_parts, true));
  KCD2S_CHECK(group.next(&first_actor, new_parts, true, true) == GroupTurn::On);
}

KCD2S_TEST(first_person_group, leaves_the_group_to_the_game_outside_first_person) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, false));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  KCD2S_CHECK(group.next(&first_actor, old_parts, false, false) == GroupTurn::None);
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, true) == GroupTurn::None);
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
}

KCD2S_TEST(first_person_group, starts_over_for_another_actor) {
  FirstPersonGroup group;
  KCD2S_CHECK(waits(group, &first_actor, old_parts, false));
  KCD2S_CHECK(group.next(&first_actor, old_parts, true, false) == GroupTurn::Off);
  KCD2S_CHECK(waits(group, &second_actor, old_parts, false));
  KCD2S_CHECK(group.next(&second_actor, old_parts, true, false) == GroupTurn::Off);
}
