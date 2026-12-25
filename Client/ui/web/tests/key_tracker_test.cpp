#include "../key_tracker.hpp"

#include <vector>

#include "kcd2s/testkit.hpp"

using kcds::web::page_keyboard::KeyTracker;
using Action = KeyTracker::Action;

namespace {
constexpr int kEnd = 0x23;
constexpr int kA = 0x41;
}  // namespace

KCD2S_TEST(key_tracker, a_key_held_when_the_page_takes_the_keyboard_is_never_handed_on) {
  KeyTracker keys;
  keys.take([](int key) { return key == kEnd; });
  // Reported as held for a long time (sent down by another program and never up): nothing.
  for (std::uint64_t now = 0; now < 21000; now += 16) {
    KCD2S_CHECK(keys.read(kEnd, true, now, true) == Action::kNone);
  }
  // Its release is not handed on either: the page never saw it go down.
  KCD2S_CHECK(keys.read(kEnd, false, 21000, true) == Action::kNone);
  // Pressed again while the page has the keyboard: the page's.
  KCD2S_CHECK(keys.read(kEnd, true, 21100, true) == Action::kPress);
  KCD2S_CHECK(keys.read(kEnd, false, 21150, true) == Action::kRelease);
}

KCD2S_TEST(key_tracker, a_press_types_repeats_when_held_and_releases_once) {
  KeyTracker keys;
  keys.take([](int) { return false; });
  KCD2S_CHECK(keys.read(kA, true, 1000, true) == Action::kPress);
  KCD2S_CHECK(keys.read(kA, true, 1499, true) == Action::kNone);
  KCD2S_CHECK(keys.read(kA, true, 1500, true) == Action::kRepeat);
  KCD2S_CHECK(keys.read(kA, true, 1532, true) == Action::kNone);
  KCD2S_CHECK(keys.read(kA, true, 1533, true) == Action::kRepeat);
  KCD2S_CHECK(keys.read(kA, false, 1600, true) == Action::kRelease);
  KCD2S_CHECK(keys.read(kA, false, 1700, true) == Action::kNone);
}

KCD2S_TEST(key_tracker, modifiers_do_not_repeat) {
  KeyTracker keys;
  keys.take([](int) { return false; });
  KCD2S_CHECK(keys.read(0x10, true, 0, false) == Action::kPress);
  KCD2S_CHECK(keys.read(0x10, true, 5000, false) == Action::kNone);
}

KCD2S_TEST(key_tracker, losing_the_keyboard_releases_only_keys_the_page_was_given) {
  KeyTracker keys;
  keys.take([](int key) { return key == kEnd; });
  KCD2S_CHECK(keys.read(kA, true, 0, true) == Action::kPress);
  std::vector<int> released;
  keys.let_go([&](int key) { released.push_back(key); });
  KCD2S_CHECK_EQ(released.size(), 1u);
  KCD2S_CHECK_EQ(released[0], kA);
  // Taken again with nothing held: a fresh press of End is handed on.
  keys.take([](int) { return false; });
  KCD2S_CHECK(keys.read(kEnd, true, 100, true) == Action::kPress);
}

KCD2S_TEST(key_tracker, end_key_reports_no_repeats_even_if_stuck_after_focus) {
  KCD2S_CHECK(!KeyTracker::auto_repeats(kEnd));
  KCD2S_CHECK(!KeyTracker::auto_repeats(0x24));  // VK_HOME
  KCD2S_CHECK(!KeyTracker::auto_repeats(0x2D));  // VK_INSERT
  KCD2S_CHECK(!KeyTracker::auto_repeats(0x1B));  // VK_ESCAPE
  KCD2S_CHECK(!KeyTracker::auto_repeats(0x10));  // VK_SHIFT
  KCD2S_CHECK(KeyTracker::auto_repeats(kA));
  KCD2S_CHECK(KeyTracker::auto_repeats(0x08));  // VK_BACK
  KCD2S_CHECK(KeyTracker::auto_repeats(0x25));  // VK_LEFT

  KeyTracker keys;
  // View opened unfocused, then focused while End reports as stuck held: ignored completely.
  keys.take([](int key) { return key == kEnd; });
  for (std::uint64_t now = 16; now < 2000; now += 16) {
    KCD2S_CHECK(keys.read(kEnd, true, now, KeyTracker::auto_repeats(kEnd)) == Action::kNone);
  }
  // Lose focus and regain it while End is still stuck held: still ignored.
  std::vector<int> released;
  keys.let_go([&](int key) { released.push_back(key); });
  KCD2S_CHECK(released.empty());
  keys.take([](int key) { return key == kEnd; });
  for (std::uint64_t now = 2016; now < 4000; now += 16) {
    KCD2S_CHECK(keys.read(kEnd, true, now, KeyTracker::auto_repeats(kEnd)) == Action::kNone);
  }
  // Even if End sticks down after focus is gained (no keyup ever arrives), it emits at most a
  // single press and never repeats every 33-47 ms.
  KCD2S_CHECK(keys.read(kEnd, false, 4000, KeyTracker::auto_repeats(kEnd)) == Action::kNone);
  KCD2S_CHECK(keys.read(kEnd, true, 4100, KeyTracker::auto_repeats(kEnd)) == Action::kPress);
  for (std::uint64_t now = 4116; now < 10000; now += 16) {
    KCD2S_CHECK(keys.read(kEnd, true, now, KeyTracker::auto_repeats(kEnd)) == Action::kNone);
  }
  KCD2S_CHECK(keys.read(kEnd, false, 10000, KeyTracker::auto_repeats(kEnd)) == Action::kRelease);
  KCD2S_CHECK(keys.read(kEnd, false, 10050, KeyTracker::auto_repeats(kEnd)) == Action::kNone);
}

KCD2S_TEST(key_tracker, transitions_distinguish_press_repeat_and_release) {
  const auto none = KeyTracker::transition(Action::kNone);
  KCD2S_CHECK(!none.send);

  const auto press = KeyTracker::transition(Action::kPress);
  KCD2S_CHECK(press.send);
  KCD2S_CHECK(!press.released);
  KCD2S_CHECK(!press.repeat);

  const auto repeat = KeyTracker::transition(Action::kRepeat);
  KCD2S_CHECK(repeat.send);
  KCD2S_CHECK(!repeat.released);
  KCD2S_CHECK(repeat.repeat);

  const auto release = KeyTracker::transition(Action::kRelease);
  KCD2S_CHECK(release.send);
  KCD2S_CHECK(release.released);
  KCD2S_CHECK(!release.repeat);
}
