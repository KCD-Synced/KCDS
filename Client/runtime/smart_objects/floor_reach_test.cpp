// Which floor a placed smart object's entity stands on, as the player's feet see it.
#include "floor_reach.hpp"

#include "kcd2s/testkit.hpp"

namespace floors = kcds::runtime::smart_objects::floors;

KCD2S_TEST(smart_object_floors, a_bed_on_the_players_floor_is_used) {
  // A bed's trigger stands a little above its floor; the player lying in it a little above that.
  KCD2S_CHECK(!floors::on_other_floor(10.0f, 10.36f));
  KCD2S_CHECK(!floors::on_other_floor(10.6f, 10.36f));
  // A shelf at head height and a step down are still the player's floor.
  KCD2S_CHECK(!floors::on_other_floor(10.0f, 12.1f));
  KCD2S_CHECK(!floors::on_other_floor(10.0f, 9.2f));
}

KCD2S_TEST(smart_object_floors, a_bed_a_storey_up_or_down_is_passed_over) {
  // A city house's upper floor is 5 m up, a cottage's 2.6 m.
  KCD2S_CHECK(floors::on_other_floor(10.0f, 15.33f));
  KCD2S_CHECK(floors::on_other_floor(10.0f, 12.96f));
  // From upstairs, a bed on the floor below.
  KCD2S_CHECK(floors::on_other_floor(12.6f, 10.36f));
  KCD2S_CHECK(floors::on_other_floor(15.0f, 10.36f));
}
