#include "../navmesh_scheduler.hpp"

#include <chrono>
#include <vector>

#include "kcd2s/testkit.hpp"

namespace {

using namespace kcds::runtime::world::navmesh_paths;
using namespace std::chrono_literals;

constexpr float kFrom[3] = {1, 2, 3};
constexpr float kTo[3] = {10, 20, 30};

// Give each operation a known cost. The fake search visits the same nodes regardless of how
// its work is sliced, recording a corner at fixed intervals.
struct Search {
  Clock::time_point time{};
  Path path;
  int nodes = 512;
  int largest_slice = 0;
  int steps = 0;
  int finalized = 0;
  std::vector<std::int64_t> started;
  std::vector<std::int64_t> replies;
  std::vector<float> corners;

  Phase initialize(const Request& request) {
    time += 500us;
    started.push_back(request.order ? -std::int64_t(request.order->npc_id) : request.id);
    path = {};
    corners.assign(request.from, request.from + 3);
    return request.nearest ? Phase::Deliver : Phase::Step;
  }

  Phase step(int limit) {
    time += 500us;
    ++steps;
    largest_slice = std::max(largest_slice, limit);
    const int end = std::min(nodes, path.iterations + limit);
    while (path.iterations < end) {
      ++path.iterations;
      if (path.iterations % 1024 == 0) {
        corners.insert(corners.end(), {float(path.iterations), 5, 6});
      }
    }
    return path.iterations == nodes ? Phase::Finalize : Phase::Step;
  }

  void finalize() {
    time += 500us;
    ++finalized;
    path.status = Path::Status::Found;
    path.reaches = true;
    path.points = corners;
  }

  void tick(Scheduler& scheduler, Clock::duration budget = kFrameBudget) {
    scheduler.frame(
        *this,
        [this](const Request& request, const Path&) {
          time += 500us;
          replies.push_back(request.id);
        },
        [this] { return time; }, time + budget);
  }
};

Request script(std::int64_t id) {
  Request request;
  request.id = id;
  return request;
}

}  // namespace

KCD2S_TEST(navmesh_scheduler, slices_a_full_search_without_changing_the_result) {
  Scheduler scheduler;
  Search search;
  search.nodes = 32768;
  const NpcOrder order{4, 1, 7};
  KCD2S_CHECK(scheduler.submit_npc(order, kFrom, kTo));
  std::optional<Path> result;
  int frames = 0;
  while (!result && frames < 30) {
    const auto before = search.time;
    search.tick(scheduler);
    KCD2S_CHECK(search.time - before <= 2ms);
    result = scheduler.take(order);
    ++frames;
  }
  KCD2S_CHECK_EQ(frames, 17);
  KCD2S_CHECK_EQ(search.steps, 64);
  KCD2S_CHECK_EQ(search.largest_slice, 512);
  KCD2S_CHECK_EQ(search.finalized, 1);
  KCD2S_CHECK_EQ(search.started.size(), 1u);
  Search reference;
  reference.nodes = search.nodes;
  Request request;
  std::copy_n(kFrom, 3, request.from);
  reference.initialize(request);
  reference.step(reference.nodes);
  reference.finalize();
  const auto path = result.value();
  KCD2S_CHECK(path.status == reference.path.status);
  KCD2S_CHECK_EQ(path.iterations, reference.path.iterations);
  KCD2S_CHECK(path.points == reference.path.points);
  KCD2S_CHECK(path.reaches && path.complete);
  KCD2S_CHECK(!scheduler.take(order));
}

KCD2S_TEST(navmesh_scheduler, alternates_queues_and_charges_delivery_to_the_frame) {
  Scheduler scheduler;
  Search search;
  for (std::uint32_t id = 1; id <= 3; ++id) {
    KCD2S_CHECK(scheduler.submit_npc({id, 1, 1}, kFrom, kTo));
    KCD2S_CHECK(scheduler.submit_script(script(id), search.time));
  }
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.started.size(), 1u);
  KCD2S_CHECK_EQ(search.replies.size(), 1u);
  for (int i = 0; i < 5; ++i) {
    search.tick(scheduler);
  }
  KCD2S_CHECK(search.started == std::vector<std::int64_t>({1, -1, 2, -2, 3, -3}));
  KCD2S_CHECK(search.replies == std::vector<std::int64_t>({1, 2, 3}));
}

KCD2S_TEST(navmesh_scheduler, replaces_waiting_active_and_uncollected_orders) {
  Scheduler scheduler;
  Search search;
  search.nodes = 2048;
  KCD2S_CHECK(scheduler.submit_npc({1, 9, 1}, kFrom, kTo));
  KCD2S_CHECK(scheduler.submit_npc({1, 9, 2}, kFrom, kTo));
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.steps, 3);
  KCD2S_CHECK(scheduler.submit_npc({1, 9, 3}, kTo, kFrom));
  search.tick(scheduler);
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.started.size(), 2u);
  KCD2S_CHECK_EQ(search.finalized, 1);
  KCD2S_CHECK(!scheduler.take({1, 9, 1}));
  KCD2S_CHECK(!scheduler.take({1, 9, 2}));
  KCD2S_CHECK(!scheduler.take({1, 8, 3}));
  KCD2S_CHECK(!scheduler.take({2, 9, 3}));
  KCD2S_CHECK(scheduler.submit_npc({1, 9, 4}, kFrom, kTo));
  KCD2S_CHECK(!scheduler.take({1, 9, 3}));
  search.tick(scheduler);
  search.tick(scheduler);
  const auto path = scheduler.take({1, 9, 4}).value();
  KCD2S_CHECK_EQ(path.points.front(), kFrom[0]);
}

KCD2S_TEST(navmesh_scheduler, duplicates_and_delayed_orders_do_not_restart_a_search) {
  Scheduler scheduler;
  Search search;
  search.nodes = 2048;
  const NpcOrder current{1, 3, 5};
  KCD2S_CHECK(scheduler.submit_npc(current, kFrom, kTo));
  search.tick(scheduler);
  KCD2S_CHECK(scheduler.submit_npc(current, kFrom, kTo));
  KCD2S_CHECK(!scheduler.submit_npc({1, 3, 4}, kFrom, kTo));
  KCD2S_CHECK(!scheduler.submit_npc({1, 2, 6}, kFrom, kTo));
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.started.size(), 1u);
  KCD2S_CHECK_EQ(search.steps, 4);
  KCD2S_CHECK(scheduler.take(current).has_value());
}

KCD2S_TEST(navmesh_scheduler, nearest_queries_share_one_budget_across_the_whole_queue) {
  Scheduler scheduler;
  Search search;
  for (int id = 1; id <= 5; ++id) {
    auto question = script(id);
    question.nearest = true;
    KCD2S_CHECK(scheduler.submit_script(question, search.time));
  }
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.replies.size(), 2u);
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.replies.size(), 4u);
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.replies.size(), 5u);
  KCD2S_CHECK_EQ(search.steps, 0);
  KCD2S_CHECK(!scheduler.has_work());
}

KCD2S_TEST(navmesh_scheduler, synchronous_use_finishes_only_the_current_owner) {
  Scheduler scheduler;
  Search search;
  search.nodes = 2048;
  KCD2S_CHECK(scheduler.submit_npc({1, 1, 1}, kFrom, kTo));
  KCD2S_CHECK(scheduler.submit_npc({2, 1, 1}, kFrom, kTo));
  search.tick(scheduler);
  scheduler.finish_active(search, [](const Request&, const Path&) {});
  KCD2S_CHECK_EQ(search.started.size(), 1u);
  KCD2S_CHECK(scheduler.take({1, 1, 1}).has_value());
  KCD2S_CHECK(!scheduler.take({2, 1, 1}));
  KCD2S_CHECK(scheduler.has_work());
}

KCD2S_TEST(navmesh_scheduler, removal_and_authority_change_cancel_at_every_stage) {
  for (int operations = 0; operations <= 4; ++operations) {
    Scheduler scheduler;
    Search search;
    KCD2S_CHECK(scheduler.submit_npc({7, 1, 1}, kFrom, kTo));
    search.tick(scheduler, operations * 500us);
    scheduler.cancel(7);
    search.tick(scheduler);
    KCD2S_CHECK(!scheduler.take({7, 1, 1}));
    KCD2S_CHECK(scheduler.submit_npc({7, 2, 1}, kTo, kFrom));
    search.tick(scheduler);
    KCD2S_CHECK(!scheduler.take({7, 1, 1}));
    const auto path = scheduler.take({7, 2, 1}).value();
    KCD2S_CHECK_EQ(path.points.front(), kTo[0]);
  }
}

KCD2S_TEST(navmesh_scheduler, world_reset_discards_active_waiting_and_finished_routes) {
  Scheduler scheduler;
  Search search;
  for (std::uint32_t id = 1; id <= 3; ++id) {
    KCD2S_CHECK(scheduler.submit_npc({id, 1, 1}, kFrom, kTo));
  }
  search.tick(scheduler, 2500us);
  KCD2S_CHECK_EQ(search.started.size(), 2u);
  KCD2S_CHECK(scheduler.submit_script(script(5), search.time));
  const auto cancelled = scheduler.reset();
  KCD2S_CHECK_EQ(cancelled.size(), 1u);
  search.tick(scheduler);
  KCD2S_CHECK_EQ(search.finalized, 1);
  for (std::uint32_t id = 1; id <= 3; ++id) {
    KCD2S_CHECK(!scheduler.take({id, 1, 1}));
  }
  KCD2S_CHECK(scheduler.submit_script(script(6), search.time));
  search.tick(scheduler, 500us);
  KCD2S_CHECK_EQ(scheduler.reset().size(), 1u);
  search.tick(scheduler);
  KCD2S_CHECK(search.replies.empty());
}

KCD2S_TEST(navmesh_scheduler, expires_scripts_before_start_during_search_and_before_reply) {
  for (int operations = 0; operations <= 3; ++operations) {
    Scheduler scheduler;
    Search search;
    KCD2S_CHECK(scheduler.submit_script(script(1), search.time));
    KCD2S_CHECK(scheduler.submit_script(script(2), search.time));
    search.tick(scheduler, operations * 500us);
    search.time = Clock::time_point{} + 2s;
    KCD2S_CHECK(scheduler.submit_script(script(3), search.time));
    search.tick(scheduler);
    KCD2S_CHECK(search.replies == std::vector<std::int64_t>({3}));
    KCD2S_CHECK_EQ(search.started.size(), operations == 0 ? 1u : 2u);
  }
}

KCD2S_TEST(navmesh_scheduler, bounds_all_work_including_active_and_unclaimed_results) {
  Scheduler scheduler;
  Search search;
  KCD2S_CHECK(scheduler.submit_npc({7, 1, 1}, kFrom, kTo));
  search.tick(scheduler, 500us);
  for (int i = 0; i < 255; ++i) {
    KCD2S_CHECK(scheduler.submit_script(script(i), search.time));
  }
  KCD2S_CHECK(!scheduler.submit_script(script(256), search.time));
  KCD2S_CHECK(!scheduler.submit_npc({8, 1, 1}, kFrom, kTo));
  search.tick(scheduler, 1500us);
  KCD2S_CHECK(!scheduler.submit_npc({8, 1, 1}, kFrom, kTo));
  KCD2S_CHECK(scheduler.submit_npc({7, 1, 2}, kFrom, kTo));
  scheduler.cancel(7);
  KCD2S_CHECK(scheduler.submit_npc({8, 1, 1}, kFrom, kTo));
}

KCD2S_TEST(navmesh_scheduler, stops_a_search_still_in_progress_at_the_node_limit) {
  Scheduler scheduler;
  Search search;
  search.nodes = kQueryNodes + 1;
  KCD2S_CHECK(scheduler.submit_npc({1, 1, 1}, kFrom, kTo));
  search.tick(scheduler, 1s);
  const auto path = scheduler.take({1, 1, 1}).value();
  KCD2S_CHECK(path.status == Path::Status::Failed);
  KCD2S_CHECK_EQ(path.iterations, 32768);
  KCD2S_CHECK_EQ(search.steps, 64);
  KCD2S_CHECK_EQ(search.finalized, 0);
}
