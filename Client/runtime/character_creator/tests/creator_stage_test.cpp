#include "../creator_stage.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::character_creator::kOpenTimeoutMs;
using kcds::runtime::character_creator::StageLifecycle;
using kcds::runtime::character_creator::StagePhase;
using kcds::runtime::character_creator::StageStep;

KCD2S_TEST(creator_stage, opening_enters_open_when_player_page_appears) {
  StageLifecycle stage;
  KCD2S_CHECK(!stage.active());
  stage.start_opening(1000);
  KCD2S_CHECK(stage.active());
  KCD2S_CHECK(stage.phase == StagePhase::kOpening);
  // While the page is still opening before the deadline, the stage waits.
  KCD2S_CHECK(stage.step(true, true, false, 1500) == StageStep::kStay);
  KCD2S_CHECK(stage.phase == StagePhase::kOpening);
  // Once the player page appears, the stage transitions to open.
  KCD2S_CHECK(stage.step(true, true, true, 1600) == StageStep::kEnteredOpen);
  KCD2S_CHECK(stage.phase == StagePhase::kOpen);
  KCD2S_CHECK(stage.step(true, true, true, 2000) == StageStep::kStay);
}

KCD2S_TEST(creator_stage, opening_times_out_when_player_page_never_appears) {
  StageLifecycle stage;
  stage.start_opening(5000);
  KCD2S_CHECK(stage.step(true, true, false, 5000 + kOpenTimeoutMs - 1) == StageStep::kStay);
  KCD2S_CHECK(stage.active());
  KCD2S_CHECK(stage.step(true, true, false, 5000 + kOpenTimeoutMs) == StageStep::kTimedOut);
  KCD2S_CHECK(!stage.active());
  KCD2S_CHECK(stage.phase == StagePhase::kIdle);
}

KCD2S_TEST(creator_stage, leaving_player_page_while_open_reports_left) {
  StageLifecycle stage;
  stage.start_opening(100);
  KCD2S_CHECK(stage.step(true, true, true, 120) == StageStep::kEnteredOpen);
  KCD2S_CHECK(stage.step(true, true, false, 200) == StageStep::kLeft);
  KCD2S_CHECK(!stage.active());
}

KCD2S_TEST(creator_stage, losing_world_while_active_reports_interrupted) {
  StageLifecycle stage;
  stage.start_opening(100);
  KCD2S_CHECK(stage.step(false, false, false, 150) == StageStep::kInterrupted);
  KCD2S_CHECK(!stage.active());

  stage.start_opening(200);
  KCD2S_CHECK(stage.step(true, true, true, 220) == StageStep::kEnteredOpen);
  KCD2S_CHECK(stage.step(false, true, true, 300) == StageStep::kInterrupted);
  KCD2S_CHECK(!stage.active());
}

KCD2S_TEST(creator_stage, reset_on_world_leave_allows_clean_rejoin_open) {
  StageLifecycle stage;
  stage.start_opening(1000);
  KCD2S_CHECK(stage.active());
  // Leaving to the main menu resets the stage so rejoin starts idle.
  stage.reset();
  KCD2S_CHECK(!stage.active());
  KCD2S_CHECK(stage.phase == StagePhase::kIdle);
  KCD2S_CHECK(stage.step(true, true, false, 2000) == StageStep::kStay);
  // Opening again in the next world starts a fresh timeout window.
  stage.start_opening(10000);
  KCD2S_CHECK(stage.step(true, true, false, 10000 + kOpenTimeoutMs - 1) == StageStep::kStay);
  KCD2S_CHECK(stage.step(true, true, true, 10000 + kOpenTimeoutMs) == StageStep::kEnteredOpen);
  KCD2S_CHECK(stage.phase == StagePhase::kOpen);
}
