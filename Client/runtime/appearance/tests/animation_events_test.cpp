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

KCD2S_TEST(animation_events, a_male_clip_without_hand_cues_gets_its_female_twins) {
  const std::string merged = animation_events::merged(kMale, kFemale);
  const std::string water = entry(merged, "animations/humans/male/farmer/farmer_get_water.caf");
  KCD2S_CHECK(water.find("bag_open") != std::string::npos);
  KCD2S_CHECK(water.find("spawnItem,747151e4,Right") != std::string::npos);
  KCD2S_CHECK(water.find("despawnItem,Right") != std::string::npos);
  // Only the hand cues come over, not the twin's sounds.
  KCD2S_CHECK(water.find("pocket") == std::string::npos);
}

KCD2S_TEST(animation_events, a_male_clip_with_its_own_hand_cues_keeps_them) {
  const std::string merged = animation_events::merged(kMale, kFemale);
  const std::string hammer = entry(merged, "animations/humans/male/smith/smith_hammer.caf");
  KCD2S_CHECK(hammer.find("attachRight") != std::string::npos);
  KCD2S_CHECK(hammer.find("spawnItem,other") == std::string::npos);
}

KCD2S_TEST(animation_events, the_female_clips_follow_the_male_ones_once) {
  const std::string merged = animation_events::merged(kMale, kFemale);
  KCD2S_CHECK(count(merged, "<anim_event_list>") == 1);
  KCD2S_CHECK(count(merged, "</anim_event_list>") == 1);
  KCD2S_CHECK(count(merged, "<animation name=") == 5);
  KCD2S_CHECK(merged.find("animations/humans/female/maid/sweep.caf") >
              merged.find("animations/humans/male/smith/smith_hammer.caf"));
  KCD2S_CHECK(count(merged, "spawnItem,747151e4,Right") == 2);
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
  const std::string merged = animation_events::merged(kMale, female);
  const std::string water = entry(merged, "animations/humans/male/farmer/farmer_get_water.caf");
  KCD2S_CHECK(water.find("spawnItem") == std::string::npos);
}

KCD2S_TEST(animation_events, not_event_lists_give_nothing) {
  KCD2S_CHECK(animation_events::merged("nothing", kFemale).empty());
  KCD2S_CHECK(animation_events::merged(kMale, "").empty());
}
