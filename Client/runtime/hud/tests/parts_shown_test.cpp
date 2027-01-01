#include "../parts_shown.hpp"

#include <initializer_list>
#include <string>
#include <vector>

#include "kcd2s/testkit.hpp"

using namespace kcds::runtime::hud::parts_shown;

namespace {

std::vector<ClipSeen> clips(std::initializer_list<ClipSeen> list) {
  return std::vector<ClipSeen>(list);
}

constexpr ClipSeen kShown{true, 1.0};

}  // namespace

KCD2S_TEST(hud_parts_shown, a_part_is_drawn_when_every_clip_down_to_it_shows) {
  KCD2S_CHECK(drawn(true, clips({kShown, kShown, kShown, kShown}), 4));
  KCD2S_CHECK(drawn(true, clips({kShown}), 1));
}

KCD2S_TEST(hud_parts_shown, a_hidden_element_hides_every_part) {
  KCD2S_CHECK(!drawn(false, clips({kShown, kShown, kShown, kShown}), 4));
}

KCD2S_TEST(hud_parts_shown, a_hidden_clip_on_the_way_hides_the_part) {
  // The game hides its Stats clip (the frame itself) or a clip above it (bc).
  KCD2S_CHECK(!drawn(true, clips({kShown, kShown, kShown, ClipSeen{false, 1.0}}), 4));
  KCD2S_CHECK(!drawn(true, clips({kShown, ClipSeen{false, 1.0}, kShown, kShown}), 4));
}

KCD2S_TEST(hud_parts_shown, a_missing_clip_hides_the_part) {
  KCD2S_CHECK(!drawn(true, clips({kShown, kShown}), 4));
  KCD2S_CHECK(!drawn(true, clips({}), 1));
}

KCD2S_TEST(hud_parts_shown, alpha_carries_to_the_children) {
  // Faded out on its own, or by its parents together.
  KCD2S_CHECK(!drawn(true, clips({kShown, kShown, ClipSeen{true, 0.0}}), 3));
  KCD2S_CHECK(!drawn(true, clips({ClipSeen{true, 0.09}, ClipSeen{true, 0.1}, kShown}), 3));
  // Half faded still shows.
  KCD2S_CHECK(drawn(true, clips({kShown, ClipSeen{true, 0.5}, kShown}), 3));
}

KCD2S_TEST(hud_parts_shown, a_new_runtime_hears_of_every_part) {
  Report report;
  report.see(Shown{true, false, true});
  const std::vector<Change> first = report.take();
  KCD2S_CHECK_EQ(first.size(), kPartCount);
  KCD2S_CHECK(first[0].shown);
  KCD2S_CHECK(!first[1].shown);
  KCD2S_CHECK(first[2].shown);
  // Nothing changed since.
  KCD2S_CHECK(report.take().empty());
  report.forget();
  KCD2S_CHECK_EQ(report.take().size(), kPartCount);
}

KCD2S_TEST(hud_parts_shown, the_photo_mode_is_told_beside_the_parts) {
  Report report;
  report.see(Shown{true, true, true, false});
  report.take();
  // The photo mode hides the frame and the compass; the HUD itself stays shown.
  report.see(Shown{true, false, false, true});
  const std::vector<Change> opened = report.take();
  KCD2S_CHECK_EQ(opened.size(), std::size_t(3));
  KCD2S_CHECK_EQ(opened[2].part, kPhotoMode);
  KCD2S_CHECK(opened[2].shown);
  KCD2S_CHECK_EQ(std::string(kPartNames[kPhotoMode]), std::string("photoMode"));
}

KCD2S_TEST(hud_parts_shown, only_the_parts_that_changed_are_told) {
  Report report;
  report.see(Shown{true, true, true});
  report.take();
  // The game hides the frame and the compass for an interaction.
  report.see(Shown{true, false, false});
  const std::vector<Change> hidden = report.take();
  KCD2S_CHECK_EQ(hidden.size(), std::size_t(2));
  KCD2S_CHECK_EQ(hidden[0].part, std::size_t(1));
  KCD2S_CHECK(!hidden[0].shown);
  KCD2S_CHECK_EQ(hidden[1].part, std::size_t(2));
  // Hidden and shown again before the network thread looked: nothing to tell.
  report.see(Shown{false, false, false});
  report.see(Shown{true, false, false});
  KCD2S_CHECK(report.take().empty());
}
