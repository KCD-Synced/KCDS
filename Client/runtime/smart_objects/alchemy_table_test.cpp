// What a placed alchemy table is given that its prefab lacks.
#include <set>
#include <string>
#include <string_view>

#include "alchemy_table_parts.hpp"
#include "kcd2s/testkit.hpp"

namespace table = kcds::runtime::smart_objects::alchemy_table;

namespace {

bool linked(std::string_view from, std::string_view name) {
  for (const table::Link& link : table::kLinks) {
    if (link.from == from && link.name == name) {
      return true;
    }
  }
  return false;
}

}  // namespace

KCD2S_TEST(alchemy_table, the_kettle_hangs_on_a_halter_the_table_knows) {
  KCD2S_CHECK(linked(table::kTable, "alchemy_kettle_halter"));
}

KCD2S_TEST(alchemy_table, the_kettle_has_every_effect_the_minigame_looks_for) {
  // The minigame tells the kettle's effects apart by these words in their links' names.
  for (const char* word : {"particle_fireplace_pot", "particle_fireplace_big_pot",
                           "particle_fireplace_distilery", "light_fireplace_pot",
                           "light_fireplace_distilery", "smoke", "bubble", "splash", "bellows"}) {
    bool found = false;
    for (const table::Link& link : table::kLinks) {
      found = found || (std::string_view(link.from) == table::kKettle &&
                        std::string_view(link.name).find(word) != std::string_view::npos);
    }
    KCD2S_CHECK(found);
  }
}

KCD2S_TEST(alchemy_table, no_thing_is_linked_twice) {
  std::set<std::string> targets;
  for (const table::Link& link : table::kLinks) {
    KCD2S_CHECK(targets.insert(link.to).second);
  }
}

KCD2S_TEST(alchemy_table, the_phial_on_the_shelf_is_the_one_taken) {
  KCD2S_CHECK(std::string_view(table::kPhials[0].entity) == "AlchemyItem_potion_flask3");
  KCD2S_CHECK(table::kPhials[0].type == 5);
  KCD2S_CHECK(table::kPhials[1].type == 17);
  KCD2S_CHECK(std::string_view(table::kPhials[0].place) != table::kPhials[1].place);
}
