#include "../kettles.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::inventory;

// The server names a placed pot by its kettle trigger's EntityGuid
// (Backend/scripting/runtimes/js/cookpot/spawned_pots.cjs): prop 4144's trigger, place 6 of the
// village hearth, is 0xb925160a7adbc79d there.
KCD2S_TEST(kettles, a_placed_pot_is_named_as_the_server_names_it) {
  KCD2S_CHECK(placed_pot_guid(0xb925160a7adbc79dULL) == "6b637370-0000-0000-b925-160a7adbc79d");
  KCD2S_CHECK(placed_pot_guid(1) == "6b637370-0000-0000-0000-000000000001");
}

KCD2S_TEST(kettles, a_level_trigger_names_its_fireplace) {
  KCD2S_CHECK(fireplace_of_name("KettleActionTrigger1[Fireplace/fireplace_home5_"
                                "29410BF0-15C5-4A2B-9C1D-0123456789AB]") ==
              "29410bf0-15c5-4a2b-9c1d-0123456789ab");
  // A placed fireplace's trigger has no level name with a GUID.
  KCD2S_CHECK(fireplace_of_name("KettleActionTrigger1").empty());
  KCD2S_CHECK(fireplace_of_name(nullptr).empty());
}

}  // namespace
