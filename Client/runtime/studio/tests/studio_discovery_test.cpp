// The studio's level discovery (studio/studio_discovery.hpp): the states Uninitialized ->
// MarkerMounted -> Ready, the failures (no marker, no in-memory pak support, no level), the late
// listing, a repeated entry, the menu start's rollback and the bounded wait of a world.
#include "../studio_discovery.hpp"

#include <string>

#include "kcd2s/testkit.hpp"

namespace studio = kcds::runtime::studio;
using studio::LevelError;
using studio::LevelState;

namespace {

// The game, as Discovery::provide sees it.
struct FakeGame {
  bool paks = true;
  LevelError provision_result = LevelError::None;
  bool is_listed = false;
  bool listing_dead = false;
  int provisioned = 0;
  int requested = 0;
  int paks_asked = 0;

  bool memory_paks_available() {
    ++paks_asked;
    return paks;
  }
  LevelError provision_level() {
    ++provisioned;
    return provision_result;
  }
  bool listed() {
    return is_listed;
  }
  bool listing_failed() {
    return listing_dead;
  }
  void request_listing() {
    ++requested;
  }
};

}  // namespace

KCD2S_TEST(studio_discovery, starts_uninitialized_without_an_error) {
  studio::Discovery discovery;
  KCD2S_CHECK(discovery.state() == LevelState::Uninitialized);
  KCD2S_CHECK(discovery.error() == LevelError::None);
  KCD2S_CHECK(!discovery.ready());
}

KCD2S_TEST(studio_discovery, uninitialized_to_marker_mounted_to_ready) {
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(true);
  KCD2S_CHECK(discovery.state() == LevelState::MarkerMounted);
  // The marker alone is not ready: the level's bytes are not provided.
  KCD2S_CHECK(!discovery.ready());
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Ready);
  KCD2S_CHECK(discovery.error() == LevelError::None);
  KCD2S_CHECK_EQ(game.provisioned, 1);
  // The marker was mounted at startup: no rescan is ever asked for.
  KCD2S_CHECK_EQ(game.requested, 0);
}

KCD2S_TEST(studio_discovery, the_level_alone_is_not_ready_before_its_marker) {
  studio::Discovery discovery;
  FakeGame game;
  // The early start (the marker is mounted later with the mod paks): only the bytes, no rescan.
  KCD2S_CHECK(!discovery.provide(game, false));
  KCD2S_CHECK(discovery.state() == LevelState::Uninitialized);
  KCD2S_CHECK(discovery.error() == LevelError::ListingPending);
  KCD2S_CHECK_EQ(game.provisioned, 1);
  KCD2S_CHECK_EQ(game.requested, 0);
  // The marker comes: ready, and the level is not made again.
  discovery.marker_result(true);
  KCD2S_CHECK(discovery.state() == LevelState::MarkerMounted || discovery.ready());
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK(discovery.ready());
  KCD2S_CHECK_EQ(game.provisioned, 1);
}

KCD2S_TEST(studio_discovery, fails_without_memory_paks_before_making_anything) {
  studio::Discovery discovery;
  FakeGame game;
  game.paks = false;
  discovery.marker_result(true);
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Failed);
  KCD2S_CHECK(discovery.error() == LevelError::MemoryPaksUnavailable);
  // Checked first: no level was made for a game that could not serve it.
  KCD2S_CHECK_EQ(game.provisioned, 0);
  KCD2S_CHECK(!discovery.ready());
  // Failed is not final: the hooks come, the next attempt succeeds.
  game.paks = true;
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Ready);
  KCD2S_CHECK(discovery.error() == LevelError::None);
}

KCD2S_TEST(studio_discovery, fails_without_the_level) {
  studio::Discovery discovery;
  FakeGame game;
  game.provision_result = LevelError::LevelUnavailable;
  discovery.marker_result(true);
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Failed);
  KCD2S_CHECK(discovery.error() == LevelError::LevelUnavailable);
  game.provision_result = LevelError::None;
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK(discovery.ready());
}

KCD2S_TEST(studio_discovery, rejected_level_pak_is_retried_even_with_a_mounted_marker) {
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(true);
  game.provision_result = LevelError::LevelPakRejected;
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Failed);
  KCD2S_CHECK(discovery.error() == LevelError::LevelPakRejected);
  KCD2S_CHECK(!discovery.ready());
  // A repeated marker result cannot stand in for acceptance of the bytes.
  discovery.marker_result(true);
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK_EQ(game.provisioned, 2);
  game.provision_result = LevelError::None;
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK(discovery.error() == LevelError::None);
  KCD2S_CHECK(discovery.ready());
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK_EQ(game.provisioned, 3);
}

KCD2S_TEST(studio_discovery, fails_without_a_marker_when_the_late_listing_failed) {
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(false);
  KCD2S_CHECK(discovery.state() == LevelState::Failed);
  KCD2S_CHECK(discovery.error() == LevelError::MarkerNotMounted);
  game.listing_dead = true;
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Failed);
  KCD2S_CHECK(discovery.error() == LevelError::MarkerNotMounted);
  KCD2S_CHECK(!discovery.ready());
}

KCD2S_TEST(studio_discovery, late_listing_waits_asks_once_and_becomes_ready) {
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(false);
  // Not mounted at startup: a rescan is asked for, once, and the level waits for it.
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK(discovery.error() == LevelError::ListingPending);
  KCD2S_CHECK(discovery.state() != LevelState::Ready);
  KCD2S_CHECK_EQ(game.requested, 1);
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK(!discovery.provide(game));
  KCD2S_CHECK_EQ(game.requested, 1);
  KCD2S_CHECK_EQ(game.provisioned, 1);
  // The frames mounted the marker and the level system scanned again.
  game.is_listed = true;
  KCD2S_CHECK(discovery.provide(game));
  KCD2S_CHECK(discovery.state() == LevelState::Ready);
  KCD2S_CHECK_EQ(game.provisioned, 1);
}

KCD2S_TEST(studio_discovery, ready_is_kept_and_repeated_entry_does_nothing) {
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(true);
  KCD2S_CHECK(discovery.provide(game));
  const int paks_asked = game.paks_asked;
  // Even a game that lost its hooks is not asked again: the level was handed over for the session.
  game.paks = false;
  game.provision_result = LevelError::LevelUnavailable;
  for (int again = 0; again < 3; ++again) {
    KCD2S_CHECK(discovery.provide(game));
    KCD2S_CHECK(discovery.state() == LevelState::Ready);
  }
  KCD2S_CHECK_EQ(game.provisioned, 1);
  KCD2S_CHECK_EQ(game.paks_asked, paks_asked);
  KCD2S_CHECK_EQ(game.requested, 0);
  // A late marker result changes nothing either.
  discovery.marker_result(false);
  KCD2S_CHECK(discovery.ready());
}

KCD2S_TEST(studio_discovery, describes_every_state_and_error) {
  for (const LevelState state : {LevelState::Uninitialized, LevelState::MarkerMounted,
                                 LevelState::Ready, LevelState::Failed}) {
    KCD2S_CHECK(std::string(studio::describe(state)).size() > 3);
  }
  for (const LevelError error : {LevelError::None, LevelError::ListingPending,
                                 LevelError::MarkerNotMounted, LevelError::MemoryPaksUnavailable,
                                 LevelError::LevelUnavailable, LevelError::LevelPakRejected}) {
    KCD2S_CHECK(std::string(studio::describe(error)).size() > 3);
  }
}

namespace {

// The settings the menu's start changes: the game's developer mode and the tool's variable.
struct Settings {
  int dev_mode = 0;
  std::string tool;
};

}  // namespace

KCD2S_TEST(studio_discovery, menu_start_is_rolled_back_when_the_level_is_not_ready) {
  Settings settings;
  settings.dev_mode = 0;
  settings.tool = "";
  studio::Discovery discovery;
  FakeGame game;
  game.paks = false;
  discovery.marker_result(true);
  const Settings before = settings;
  const bool started = studio::start_with_rollback(
      [&] {
        settings.dev_mode = 1;
        settings.tool = "1";
      },
      [&] { return discovery.provide(game); },
      [&] {
        settings.dev_mode = before.dev_mode;
        settings.tool = before.tool;
      });
  KCD2S_CHECK(!started);
  KCD2S_CHECK_EQ(settings.dev_mode, before.dev_mode);
  KCD2S_CHECK_EQ(settings.tool, before.tool);
  KCD2S_CHECK(discovery.state() == LevelState::Failed);
}

KCD2S_TEST(studio_discovery, menu_start_keeps_its_settings_when_the_level_is_ready) {
  Settings settings;
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(true);
  int rollbacks = 0;
  const bool started = studio::start_with_rollback(
      [&] {
        settings.dev_mode = 1;
        settings.tool = "1";
      },
      [&] { return discovery.provide(game); }, [&] { ++rollbacks; });
  KCD2S_CHECK(started);
  KCD2S_CHECK_EQ(rollbacks, 0);
  KCD2S_CHECK_EQ(settings.dev_mode, 1);
  KCD2S_CHECK_EQ(settings.tool, std::string("1"));
}

KCD2S_TEST(studio_discovery, menu_start_twice_after_a_failure_succeeds_when_the_cause_is_gone) {
  Settings settings;
  studio::Discovery discovery;
  FakeGame game;
  discovery.marker_result(false);
  int rollbacks = 0;
  const auto start = [&] {
    return studio::start_with_rollback([&] { settings.dev_mode = 1; },
                                       [&] { return discovery.provide(game); },
                                       [&] {
                                         settings.dev_mode = 0;
                                         ++rollbacks;
                                       });
  };
  // The first press only asks for the listing; the menu is as it was.
  KCD2S_CHECK(!start());
  KCD2S_CHECK_EQ(settings.dev_mode, 0);
  KCD2S_CHECK_EQ(rollbacks, 1);
  KCD2S_CHECK_EQ(game.requested, 1);
  // The listing came; the next press starts the studio.
  game.is_listed = true;
  KCD2S_CHECK(start());
  KCD2S_CHECK_EQ(settings.dev_mode, 1);
  KCD2S_CHECK_EQ(rollbacks, 1);
  KCD2S_CHECK_EQ(game.requested, 1);
}

KCD2S_TEST(studio_discovery, a_world_waits_a_bounded_time_and_asks_once_a_second) {
  studio::ReadyWait wait(30.0, 1.0);
  using Step = studio::ReadyWait::Step;
  KCD2S_CHECK(wait.step(100.0) == Step::Retry);
  KCD2S_CHECK(wait.step(100.2) == Step::Wait);
  KCD2S_CHECK(wait.step(100.9) == Step::Wait);
  KCD2S_CHECK(wait.step(101.0) == Step::Retry);
  KCD2S_CHECK(wait.step(101.5) == Step::Wait);
  KCD2S_CHECK(wait.step(129.9) == Step::Retry);
  KCD2S_CHECK(wait.step(130.0) == Step::Expired);
  KCD2S_CHECK(wait.step(500.0) == Step::Expired);
  // A new world starts a new wait.
  wait.reset();
  KCD2S_CHECK(wait.step(500.0) == Step::Retry);
}

KCD2S_TEST(studio_discovery, a_world_that_never_stands_times_out_once) {
  studio::LoadWatch watch(120.0);
  // Not requested yet: nothing counts.
  KCD2S_CHECK(!watch.timed_out(false, false, 0.0));
  KCD2S_CHECK(!watch.timed_out(false, false, 500.0));
  // Requested: the count starts, a marker that was mounted but never listed leaves the world
  // loading and this ends it.
  KCD2S_CHECK(!watch.timed_out(true, false, 1000.0));
  KCD2S_CHECK(!watch.timed_out(true, false, 1119.0));
  KCD2S_CHECK(watch.timed_out(true, false, 1120.0));
  // Once: the start is given up, not reported every frame.
  KCD2S_CHECK(!watch.timed_out(true, false, 1121.0));
  KCD2S_CHECK(!watch.timed_out(true, false, 2000.0));
  // The next request (after the world was left) starts a new count.
  KCD2S_CHECK(!watch.timed_out(false, false, 2001.0));
  KCD2S_CHECK(!watch.timed_out(true, false, 3000.0));
  KCD2S_CHECK(watch.timed_out(true, false, 3120.0));
}

KCD2S_TEST(studio_discovery, a_world_that_stands_never_times_out) {
  studio::LoadWatch watch(120.0);
  KCD2S_CHECK(!watch.timed_out(true, false, 10.0));
  KCD2S_CHECK(!watch.timed_out(true, true, 100.0));
  KCD2S_CHECK(!watch.timed_out(true, true, 5000.0));
  // Standing resets the count: a later world that does not stand counts from its own request.
  KCD2S_CHECK(!watch.timed_out(true, false, 5001.0));
  KCD2S_CHECK(!watch.timed_out(true, false, 5100.0));
  KCD2S_CHECK(watch.timed_out(true, false, 5121.0));
}
