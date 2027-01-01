#include "../own_sounds.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::crafting::sounds::OwnSoundIds;
using kcds::runtime::crafting::sounds::trigger_for_body;

namespace {
constexpr std::array<OwnSoundIds, 3> kIds{{{11, 21}, {12, 22}, {13, 0}}};
}  // namespace

KCD2S_TEST(own_sounds, another_body_plays_the_one_with_a_range) {
  KCD2S_CHECK(trigger_for_body(kIds, 11, false) == 21);
  KCD2S_CHECK(trigger_for_body(kIds, 12, false) == 22);
}

KCD2S_TEST(own_sounds, the_local_player_keeps_their_own) {
  KCD2S_CHECK(trigger_for_body(kIds, 11, true) == 11);
}

KCD2S_TEST(own_sounds, every_other_sound_is_left_alone) {
  KCD2S_CHECK(trigger_for_body(kIds, 21, false) == 21);
  KCD2S_CHECK(trigger_for_body(kIds, 99, false) == 99);
  // No ordinary twin known, and no trigger at all.
  KCD2S_CHECK(trigger_for_body(kIds, 13, false) == 13);
  KCD2S_CHECK(trigger_for_body(kIds, 0, false) == 0);
}
