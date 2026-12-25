#include "../stat_rows.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::hud::character_stats;

KCD2S_TEST(character_stats, a_row_id_names_its_stat) {
  KCD2S_CHECK_EQ(std::string(stat_name("0:speech")), std::string("speech"));
  KCD2S_CHECK_EQ(std::string(stat_name("1:charisma")), std::string("charisma"));
  KCD2S_CHECK_EQ(std::string(stat_name("strength")), std::string("strength"));
  // The Player screen's rows start with their soul's id instead of a number.
  KCD2S_CHECK_EQ(std::string(stat_name("henry:1:vitality")), std::string("vitality"));
}

KCD2S_TEST(character_stats, hidden_by_stat_name_whatever_the_number) {
  StatRows rows;
  rows.active = true;
  rows.hidden = {"speech", "charisma"};
  KCD2S_CHECK(is_hidden(rows, "0:speech"));
  KCD2S_CHECK(is_hidden(rows, "1:charisma"));
  KCD2S_CHECK(!is_hidden(rows, "0:strength"));
  KCD2S_CHECK(!is_hidden(rows, "0:speech_bonus"));
}

KCD2S_TEST(character_stats, a_stat_set_shows_in_its_place) {
  StatRows rows;
  rows.active = true;
  rows.shown = {{"speech", "Thirst", 40}, {"noi", "Toilet", 75}};
  const StatRow* thirst = shown_for(rows, "0:speech");
  KCD2S_CHECK(thirst != nullptr);
  if (thirst) {
    KCD2S_CHECK_EQ(thirst->label, std::string("Thirst"));
    KCD2S_CHECK_EQ(thirst->value, 40);
  }
  KCD2S_CHECK(shown_for(rows, "0:noi") != nullptr);
  KCD2S_CHECK(shown_for(rows, "0:strength") == nullptr);
}

KCD2S_TEST(character_stats, labels_and_values_fit_the_panel) {
  KCD2S_CHECK_EQ(fitted_label("Thirst"), std::string("Thirst"));
  const std::string long_label(100, 'a');
  KCD2S_CHECK_EQ(fitted_label(long_label).size(), kMostLabelBytes);
  // A two-byte letter across the limit is left out whole.
  std::string accented(kMostLabelBytes - 1, 'a');
  accented += "\xC5\xBE";
  KCD2S_CHECK_EQ(fitted_label(accented).size(), kMostLabelBytes - 1);
  KCD2S_CHECK_EQ(fitted_value(42.7), 42);
  KCD2S_CHECK_EQ(fitted_value(1e9), kMostValue);
  KCD2S_CHECK_EQ(fitted_value(-1e9), -kMostValue);
}

KCD2S_TEST(character_stats, the_player_screen_list_follows_the_panel_unless_it_has_its_own) {
  StatSettings settings;
  settings.panel.active = true;
  settings.panel.hidden = {"speech"};
  // No list of its own: the list hides what the panel hides.
  KCD2S_CHECK(is_hidden(rows_for(settings, true), "henry:speech"));
  KCD2S_CHECK(&rows_for(settings, false) == &settings.panel);
  // Its own rows.
  settings.list_own = true;
  settings.list.active = true;
  settings.list.shown = {{"noi", "Needs", 3}};
  KCD2S_CHECK(!is_hidden(rows_for(settings, true), "henry:speech"));
  KCD2S_CHECK(shown_for(rows_for(settings, true), "henry:noi") != nullptr);
  KCD2S_CHECK(is_hidden(rows_for(settings, false), "0:speech"));
  // The game's own list while the panel keeps its rows.
  settings.list = {};
  KCD2S_CHECK(!rows_for(settings, true).active);
  KCD2S_CHECK(rows_for(settings, false).active);
}

KCD2S_TEST(character_stats, an_icon_is_an_img_address_inside_the_game_files) {
  KCD2S_CHECK(icon_address("img://Libs/UI/Textures/Books/Unique/kcds_needs_thirst_ui.dds"));
  KCD2S_CHECK(icon_address("imgps://Libs/UI/Textures/Icons/RPG/skill_drinking_icon.dds"));
  KCD2S_CHECK(!icon_address(""));
  KCD2S_CHECK(!icon_address("icons/thirst.dds"));
  KCD2S_CHECK(!icon_address("img://Libs/../../secret.dds"));
  KCD2S_CHECK(!icon_address("img://Libs\\UI\\x.dds"));
  KCD2S_CHECK(!icon_address(std::string("img://") + std::string(kMostIconBytes, 'a')));
}

KCD2S_TEST(character_stats, the_game_icon_of_each_panel_clip) {
  KCD2S_CHECK_EQ(game_icon(12),
                 std::string("img://Libs/UI/Textures/Icons/RPG/character_speech_icon.dds"));
  KCD2S_CHECK_EQ(game_icon(1),
                 std::string("img://Libs/UI/Textures/Icons/RPG/character_health_icon.dds"));
  KCD2S_CHECK_EQ(game_icon(2),
                 std::string("img://Libs/UI/Textures/Icons/RPG/character_rest_icon.dds"));
  KCD2S_CHECK(game_icon(0).empty());
  KCD2S_CHECK(game_icon(13).empty());
}

KCD2S_TEST(character_stats, a_clip_url_names_its_picture_escaped_or_not) {
  // As the movie reports a clip's _url (seen in game: '_' as %5F).
  const char game_url[] = "img://Libs/UI/Textures/Icons/RPG/character%5Fspeech%5Ficon.dds";
  KCD2S_CHECK(same_picture(game_url, "img://Libs/UI/Textures/Icons/RPG/character_speech_icon.dds"));
  KCD2S_CHECK(same_picture(game_url, "img://libs/ui/textures/icons/rpg/character_speech_icon.dds"));
  KCD2S_CHECK(
      !same_picture(game_url, "img://Libs/UI/Textures/Icons/RPG/character_health_icon.dds"));
  KCD2S_CHECK(same_picture("img://a/b_c.dds", "img://a/b_c.dds"));
  KCD2S_CHECK(!same_picture("", "img://a.dds"));
  // A lone or broken escape stays as it is.
  KCD2S_CHECK(same_picture("img://a%zz.dds", "img://a%zz.dds"));
  KCD2S_CHECK(same_picture("img://a%5", "img://a%5"));
}
