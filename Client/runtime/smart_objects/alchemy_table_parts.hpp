// What the game's prefab profession/apothecary/alchemyTable lacks of a working alchemy table.
//
// No level of the game uses that prefab: their tables are all built from alchemyTable_wip, and the
// older one was left as it was when the minigame changed. The minigame takes the table's things
// from its entity links, and the fire, the steam and the bellows' blast from its kettle's. The
// older prefab links neither its kettle's halter nor the kettle's effects, has its two phials the
// other way round, and shows a stove without the places the things are put back to. Below is what a
// level's table has in their stead.
#pragma once

#include <string_view>

namespace kcds::runtime::smart_objects::alchemy_table {

// The stove the older prefab's table shows, and the model of a level's table, whose helpers are the
// things' places.
inline constexpr std::string_view kStove =
    "objects/manmade/task_specific_props/alchemy/alchemy_table_b/alchemy_table_b.cgf";
inline constexpr char kPlaces[] =
    "objects/manmade/task_specific_props/alchemy/alchemy_table_master/alchemy_table_master.cgf";

// The entities of the prefab, by their names in it.
inline constexpr char kTable[] = "AlchemyTable";
inline constexpr char kHalter[] = "alchemy_kettle_halter1";
inline constexpr char kKettle[] = "AlchemyItem_alchemy_pot";
inline constexpr char kRetort[] = "AlchemyItem_retort";
inline constexpr char kSandglass[] = "AlchemyItem_sandglass";
inline constexpr char kBellows[] = "AlchemyItem_bellows";

// The kettle's halter and the bellows are characters: the minigame hangs the kettle on a joint of
// the one and plays a clip of the other. The bellows' own file in the prefab is not in the game.
inline constexpr char kHalterModel[] =
    "objects/characters/assets/alchemy_kettle_halter/alchemy_kettle_halter.cdf";
inline constexpr char kBellowsModel[] = "objects/characters/assets/bellows/bellows.chr";

// An entity link, by the names of its ends and its own.
struct Link {
  const char* from;
  const char* to;
  const char* name;
};
inline constexpr Link kLinks[] = {
    {kTable, kHalter, "alchemy_kettle_halter"},
    {kKettle, "particle_boiling_bubbles_pot", "particle_boiling_bubbles_pot"},
    {kKettle, "particles_smoke_pot", "particles_smoke_pot"},
    {kKettle, "particle_splash", "particle_splash"},
    {kKettle, "particle_fireplace_pot", "particle_fireplace_pot"},
    {kKettle, "particle_fireplace_big_pot", "particle_fireplace_big_pot"},
    {kKettle, "particle_bellows", "particle_bellows"},
    {kKettle, "particle_fireplace_distilery", "particle_fireplace_distilery"},
    {kKettle, "light_fireplace_pot", "light_fireplace_pot"},
    {kKettle, "light_fireplace_distilery", "light_fireplace_distilery"},
    {kRetort, "particle_water_drops", ""},
    {kSandglass, "sandglass", ""},
};

// The two phials: the one the brewer takes from the shelf, and the one the minigame hides until it
// stands filled on the stove. What each is (alchemy_type), its place and its model.
struct Phial {
  const char* entity;
  int type;
  const char* place;
};
inline constexpr Phial kPhials[] = {
    {"AlchemyItem_potion_flask3", 5, "dummy_potion_flask_02"},
    {"AlchemyItem_potion_flask", 17, "dummy_potion_flask"},
};
inline constexpr char kPhialModel[] =
    "objects/manmade/task_specific_props/alchemy/ceramics/potion_flask_a.cgf";

}  // namespace kcds::runtime::smart_objects::alchemy_table
