#include "../animation_events.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

namespace animation_events = kcds::runtime::appearance::animation_events;

namespace {

// The game's event files in short: a male clip without hand cues, one with its own, and a female
// twin of each plus a clip only women have.
const std::string kMale =
    "<anim_event_list>\n"
    "\t<animation name=\"animations/humans/male/farmer/farmer_get_water.caf\">\n"
    "\t\t<event name=\"audio_trigger\" time=\"0.07\" parameter=\"bag_open\" />\n"
    "\t</animation>\n"
    "\t<animation name=\"animations/humans/male/smith/smith_hammer.caf\">\n"
    "\t\t<event name=\"attachRight\" time=\"0.1\" parameter=\"hammer\" />\n"
    "\t</animation>\n"
    "</anim_event_list>\n";

const std::string kFemale =
    "<anim_event_list>\n"
    "\t<animation name=\"animations/humans/female/housekeeper/farmer_get_water.caf\">\n"
    "\t\t<event name=\"audio_trigger\" time=\"0.06\" parameter=\"pocket\" />\n"
    "\t\t<event name=\"spawnitem\" time=\"0.07448\" parameter=\"spawnItem,747151e4,Right\" />\n"
    "\t\t<event name=\"despawnitem\" time=\"0.91946\" parameter=\"despawnItem,Right\" />\n"
    "\t</animation>\n"
    "\t<animation name=\"animations/humans/female/smith/smith_hammer.caf\">\n"
    "\t\t<event name=\"spawnitem\" time=\"0.2\" parameter=\"spawnItem,other,Right\" />\n"
    "\t</animation>\n"
    "\t<animation name=\"animations/humans/female/maid/sweep.caf\">\n"
    "\t\t<event name=\"pickup\" time=\"0.1\" parameter=\"Right\" />\n"
    "\t</animation>\n"
    "</anim_event_list>\n";

std::size_t count(const std::string& text, const std::string& part) {
  std::size_t found = 0;
  for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + 1)) {
    ++found;
  }
  return found;
}

// The text of a clip's entry in an event list.
std::string entry(const std::string& events, const std::string& clip) {
  const std::size_t from = events.find("<animation name=\"" + clip + "\"");
  if (from == std::string::npos) {
    return {};
  }
  return events.substr(from, events.find("</animation>", from) - from);
}

}  // namespace

KCD2S_TEST(animation_events, the_female_clips_follow_the_male_ones_once) {
  const std::string merged = animation_events::merged(kMale, kFemale);
  KCD2S_CHECK(count(merged, "<anim_event_list>") == 1);
  KCD2S_CHECK(count(merged, "</anim_event_list>") == 1);
  KCD2S_CHECK(count(merged, "<animation name=") == 5);
  KCD2S_CHECK(merged.find("animations/humans/female/maid/sweep.caf") >
              merged.find("animations/humans/male/smith/smith_hammer.caf"));
  // The male entries stay as the game wrote them.
  const std::string water = entry(merged, "animations/humans/male/farmer/farmer_get_water.caf");
  KCD2S_CHECK(water.find("bag_open") != std::string::npos);
  KCD2S_CHECK(water.find("spawnItem") == std::string::npos);
}

KCD2S_TEST(animation_events, a_male_clip_without_hand_cues_borrows_its_female_twins) {
  const auto lent = animation_events::lent_cues(kMale, kFemale);
  const auto water = lent.find("animations/humans/male/farmer/farmer_get_water");
  KCD2S_CHECK(water != lent.end());
  if (water == lent.end()) {
    return;
  }
  // Only the hand cues, in their order, not the twin's sounds.
  KCD2S_CHECK(water->second.size() == 2);
  KCD2S_CHECK(water->second[0].event == "spawnitem");
  KCD2S_CHECK(water->second[0].time > 0.0744f && water->second[0].time < 0.0746f);
  KCD2S_CHECK(water->second[0].parameter == "spawnItem,747151e4,Right");
  KCD2S_CHECK(water->second[1].event == "despawnitem");
  KCD2S_CHECK(water->second[1].time > 0.919f && water->second[1].time < 0.92f);
}

KCD2S_TEST(animation_events, a_male_clip_with_its_own_hand_cues_borrows_nothing) {
  const auto lent = animation_events::lent_cues(kMale, kFemale);
  KCD2S_CHECK(lent.count("animations/humans/male/smith/smith_hammer") == 0);
  KCD2S_CHECK(lent.size() == 1);
}

KCD2S_TEST(animation_events, a_file_name_two_female_clips_share_lends_nothing) {
  const std::string female =
      "<anim_event_list>\n"
      "\t<animation name=\"animations/humans/female/a/farmer_get_water.caf\">\n"
      "\t\t<event name=\"spawnitem\" time=\"0.1\" parameter=\"spawnItem,one,Right\" />\n"
      "\t</animation>\n"
      "\t<animation name=\"animations/humans/female/b/farmer_get_water.caf\">\n"
      "\t\t<event name=\"spawnitem\" time=\"0.3\" parameter=\"spawnItem,two,Right\" />\n"
      "\t</animation>\n"
      "</anim_event_list>\n";
  KCD2S_CHECK(animation_events::lent_cues(kMale, female).empty());
}

KCD2S_TEST(animation_events, the_end_time_is_not_the_time) {
  const std::string female =
      "<anim_event_list>\n"
      "\t<animation name=\"animations/humans/female/a/farmer_get_water.caf\">\n"
      "\t\t<event name=\"pickup\" endTime=\"0.9\" time=\"0.25\" parameter=\"Right\" />\n"
      "\t</animation>\n"
      "</anim_event_list>\n";
  const auto lent = animation_events::lent_cues(kMale, female);
  const auto water = lent.find("animations/humans/male/farmer/farmer_get_water");
  KCD2S_CHECK(water != lent.end() && water->second.size() == 1 && water->second[0].time == 0.25f);
}

KCD2S_TEST(animation_events, a_clip_key_is_its_path_in_lower_case_without_the_extension) {
  KCD2S_CHECK(animation_events::clip_key("Animations\\Humans/Male/Farmer/Farmer_Get_Water.CAF") ==
              "animations/humans/male/farmer/farmer_get_water");
  KCD2S_CHECK(animation_events::clip_key("folder.v2/clip") == "folder.v2/clip");
}

KCD2S_TEST(animation_events, not_event_lists_give_nothing) {
  KCD2S_CHECK(animation_events::merged("nothing", kFemale).empty());
  KCD2S_CHECK(animation_events::merged(kMale, "").empty());
  KCD2S_CHECK(animation_events::lent_cues("nothing", kFemale).empty());
}
