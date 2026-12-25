#include "carried_slave.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::carry::find_slave_database;
using kcds::runtime::carry::name_crc;

KCD2S_TEST(carried_slave, the_name_crc_is_the_games) {
  // CRC-32 of "123456789".
  KCD2S_CHECK(name_crc("123456789") == 0xCBF43926u);
  KCD2S_CHECK(name_crc("") == 0u);
  // Upper case letters are lowered first.
  KCD2S_CHECK(name_crc("SlaveChar") == name_crc("slavechar"));
  KCD2S_CHECK(name_crc("Objects/A.cdf") == name_crc("objects/a.cdf"));
  KCD2S_CHECK(name_crc("objects/a.cdf") != name_crc("objects/b.cdf"));
}

KCD2S_TEST(carried_slave, only_a_held_player_body_the_game_found_nothing_for) {
  KCD2S_CHECK(find_slave_database(false, true, true));
  KCD2S_CHECK(!find_slave_database(true, true, true));
  KCD2S_CHECK(!find_slave_database(false, false, true));
  KCD2S_CHECK(!find_slave_database(false, true, false));
}

namespace {
using kcds::runtime::carry::slave_entry_order;
using kcds::runtime::carry::SlaveEntry;

const std::uint32_t male = name_crc(kcds::runtime::carry::kMaleSkeleton);
const std::uint32_t female = name_crc(kcds::runtime::carry::kFemaleSkeleton);

// The carrier class's SlaveChar entries as the game lists them.
const std::vector<SlaveEntry> table = {
    {0x54433a25u, "Animations/Mannequin/ADB/kcd_relatedMale_male_database.adb"},
    {0xe369bfddu, "Animations/Mannequin/ADB/kcd_relatedFemale_male_database.adb"},
    {0x54433a25u, "Animations/Mannequin/ADB/kcd_corps_database.adb"},
    {0x476636d5u, "Animations/Mannequin/ADB/kcd_slaveHorse_database.adb"},
    {0xe369bfddu, "Animations/Mannequin/ADB/kcd_slavefemale_database.adb"},
    {male, "Animations/Mannequin/ADB/kcd_relatedMale_male_database.adb"},
    {female, "Animations/Mannequin/ADB/kcd_relatedFemale_male_database.adb"},
    {male, "Animations/Mannequin/ADB/kcd_corps_database.adb"},
    {female, "Animations/Mannequin/ADB/kcd_slavefemale_database.adb"},
    {0x78a87d4eu, "Animations/Mannequin/ADB/kcd_slavecow_database.adb"},
};
}  // namespace

KCD2S_TEST(carried_slave, the_game_skeletons_have_the_tables_crcs) {
  KCD2S_CHECK(male == 0x31f6c84cu);
  KCD2S_CHECK(female == 0x84cc45d7u);
}

KCD2S_TEST(carried_slave, a_woman_takes_the_female_skeletons_entries_first) {
  const auto order = slave_entry_order(table, true, 0);
  KCD2S_CHECK(order.size() == 2);
  KCD2S_CHECK(order[0] == 6);  // relatedFemale_male, what an NPC woman's body gets
  KCD2S_CHECK(order[1] == 1);  // relatedFemale_male listed for another file
}

KCD2S_TEST(carried_slave, a_man_takes_the_male_skeletons_entries_first) {
  const auto order = slave_entry_order(table, false, 0);
  KCD2S_CHECK(order.size() == 4);
  KCD2S_CHECK(order[0] == 5);  // relatedMale_male, what an NPC man's body gets
  KCD2S_CHECK(order[1] == 7);  // corps
  KCD2S_CHECK(order[2] == 0);  // the same listed for another file
  KCD2S_CHECK(order[3] == 2);
}

KCD2S_TEST(carried_slave, only_carried_body_databases_are_tried) {
  const std::vector<SlaveEntry> named = {
      {1, "kcd_slavefemale_database.adb"},
      {2, "kcd_corps_female_database.adb"},
      {3, "kcd_relatedFemale_male_database.adb"},
      {4, "kcd_corps_database.adb"},
  };
  const auto woman = slave_entry_order(named, true, 0);
  KCD2S_CHECK(woman.size() == 2);
  KCD2S_CHECK(woman[0] == 1);
  KCD2S_CHECK(woman[1] == 2);
  const auto man = slave_entry_order(named, false, 0);
  KCD2S_CHECK(man.size() == 1);
  KCD2S_CHECK(man[0] == 3);
}

KCD2S_TEST(carried_slave, a_player_woman_on_the_male_clips_is_carried_as_a_man) {
  using kcds::runtime::carry::carry_as_female;
  KCD2S_CHECK(!carry_as_female(true, true, true));
  KCD2S_CHECK(!carry_as_female(true, true, false));
  KCD2S_CHECK(carry_as_female(true, false, true));
  KCD2S_CHECK(!carry_as_female(true, false, false));
  KCD2S_CHECK(!carry_as_female(false, false, true));
  KCD2S_CHECK(!carry_as_female(false, true, true));
}

KCD2S_TEST(carried_slave, a_carried_ragdoll_is_made_living_until_the_put_down) {
  using kcds::runtime::carry::animate_carried_body;
  KCD2S_CHECK(animate_carried_body(4, 3));
  KCD2S_CHECK(animate_carried_body(5, 2));
  KCD2S_CHECK(animate_carried_body(5, 3));
  KCD2S_CHECK(!animate_carried_body(5, 1));
  KCD2S_CHECK(!animate_carried_body(5, 0));
  KCD2S_CHECK(!animate_carried_body(5, -1));
  KCD2S_CHECK(!animate_carried_body(6, 3));
  KCD2S_CHECK(!animate_carried_body(7, 3));
  KCD2S_CHECK(!animate_carried_body(0, 3));
}

KCD2S_TEST(carried_slave, the_carriers_class_first_then_borrowed) {
  const std::vector<SlaveEntry> classes = {
      {male, "kcd_relatedMale_male_database.adb", 7},
      {male, "kcd_relatedMale_male_database.adb", 9},
      {male, "kcd_corps_database.adb", 9},
      {male, "kcd_slavefemale_database.adb", 9},
  };
  // A carrier of class 9 takes its own, as before.
  const auto own = slave_entry_order(classes, false, 9);
  KCD2S_CHECK(own.size() == 3);
  KCD2S_CHECK(own[0] == 1);
  KCD2S_CHECK(own[1] == 2);
  KCD2S_CHECK(own[2] == 0);
  // A carrier of a class with no carried body database borrows every other class's, in order.
  const auto borrowed = slave_entry_order(classes, false, 5);
  KCD2S_CHECK(borrowed.size() == 3);
  KCD2S_CHECK(borrowed[0] == 0);
  KCD2S_CHECK(borrowed[1] == 1);
  KCD2S_CHECK(borrowed[2] == 2);
}

KCD2S_TEST(carried_slave, a_carried_body_without_a_clip_gets_the_idle_again) {
  using kcds::runtime::carry::restart_slave_clip;
  KCD2S_CHECK(restart_slave_clip(5, 0.25, true));
  KCD2S_CHECK(restart_slave_clip(5, 3.0, true));
  KCD2S_CHECK(!restart_slave_clip(5, 0.1, true));
  KCD2S_CHECK(!restart_slave_clip(5, 3.0, false));
  KCD2S_CHECK(!restart_slave_clip(4, 3.0, true));
  KCD2S_CHECK(!restart_slave_clip(7, 3.0, true));
}

KCD2S_TEST(carried_slave, a_leftover_carried_action_ends_after_the_release) {
  using kcds::runtime::carry::end_stale_carried;
  KCD2S_CHECK(end_stale_carried(false, 2.0, true));
  KCD2S_CHECK(end_stale_carried(false, 30.0, true));
  KCD2S_CHECK(!end_stale_carried(false, 1.0, true));
  KCD2S_CHECK(!end_stale_carried(true, 30.0, true));
  KCD2S_CHECK(!end_stale_carried(false, 30.0, false));
}

KCD2S_TEST(carried_slave, no_entries_no_order) {
  KCD2S_CHECK(slave_entry_order({}, true, 0).empty());
}
