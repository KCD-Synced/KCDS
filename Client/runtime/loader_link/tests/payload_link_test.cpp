#include "../payload_link.hpp"

#include "kcd2s/testkit.hpp"

namespace link = kcds::runtime::loader_link;

KCD2S_TEST(payload_link, a_veto_leaves_the_client_running_and_a_retry_can_stop_it) {
  static bool allowed = false;
  static int checks = 0;
  static int preparations = 0;
  link::set_unload_guard([](link::UnloadPhase phase) {
    if (phase == link::UnloadPhase::Check) {
      ++checks;
    } else {
      ++preparations;
    }
    return allowed;
  });
  int wakes = 0;
  int steps = 0;
  link::on_stop("worker", [&] { ++wakes; });
  link::on_unload("owner", [&] {
    ++steps;
    return true;
  });

  // Refuse the request before reaching the loader or pausing any hooks.
  KCD2S_CHECK(!link::request_swap(L"other.dll", ""));
  KCD2S_CHECK_EQ(checks, 1);
  KCD2S_CHECK_EQ(preparations, 0);
  KCD2S_CHECK(!link::take_unload_refusal());
  // The loader may already have accepted a request before the guard became blocking.
  KCD2S_CHECK(link::prepare_unload() != 0);
  KCD2S_CHECK_EQ(preparations, 1);
  KCD2S_CHECK(link::take_unload_refusal());
  KCD2S_CHECK(!link::take_unload_refusal());
  KCD2S_CHECK(!link::stopping());
  KCD2S_CHECK_EQ(wakes, 0);
  KCD2S_CHECK_EQ(steps, 0);

  allowed = true;
  KCD2S_CHECK_EQ(link::prepare_unload(), 0);
  KCD2S_CHECK_EQ(preparations, 2);
  KCD2S_CHECK(link::stopping());
  KCD2S_CHECK_EQ(wakes, 1);
  KCD2S_CHECK_EQ(steps, 1);
}
