#include "../quiet_body.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::appearance::cut::QuietBody;

namespace {

int coat = 0;
int dress = 0;

// True when the body was being dressed in one of the frames.
bool frames(QuietBody& body, int count, bool asked, bool binding, void* wears = &coat) {
  bool dressed = false;
  for (int frame = 0; frame < count; ++frame) {
    dressed = body.frame(asked, binding, {wears}) || dressed;
  }
  return dressed;
}

}  // namespace

KCD2S_TEST(quiet_body, skins_wait_some_frames_after_they_are_asked_for) {
  QuietBody body;
  KCD2S_CHECK(!body.quiet());
  KCD2S_CHECK(!frames(body, 4, true, false) && !body.quiet());
  // Once for the whole body: it stays so for the pieces after the first.
  frames(body, 1, true, false);
  KCD2S_CHECK(body.quiet());
  frames(body, 20, true, false);
  KCD2S_CHECK(body.quiet());
}

KCD2S_TEST(quiet_body, pieces_being_bound_start_the_wait_again) {
  QuietBody body;
  frames(body, 10, true, false);
  KCD2S_CHECK(frames(body, 1, true, true) && !body.quiet());
  KCD2S_CHECK(frames(body, 40, true, true) && !body.quiet());
  frames(body, 5, true, false);
  KCD2S_CHECK(body.quiet());
}

KCD2S_TEST(quiet_body, other_clothes_start_it_before_the_pieces_show_them) {
  QuietBody body;
  frames(body, 10, true, false);
  KCD2S_CHECK(body.quiet());
  KCD2S_CHECK(frames(body, 1, true, false, &dress) && !body.quiet());
  // Told once.
  KCD2S_CHECK(!frames(body, 4, true, false, &dress) && !body.quiet());
  frames(body, 1, true, false, &dress);
  KCD2S_CHECK(body.quiet());
  // Also for a skin that lies ready and is not asked for any more.
  KCD2S_CHECK(frames(body, 1, false, false));
}

KCD2S_TEST(quiet_body, the_wait_starts_again_when_nothing_was_asked_for) {
  QuietBody body;
  frames(body, 10, true, false);
  frames(body, 1, false, false);
  KCD2S_CHECK(!body.quiet());
  frames(body, 10, false, false);
  KCD2S_CHECK(!body.quiet());
}
