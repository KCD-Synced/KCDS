// One engine-thread search shared by script questions and simulator orders.
#pragma once

#include <algorithm>
#include <chrono>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <utility>

#include "navmesh_paths.hpp"

namespace kcds::runtime::world::navmesh_paths {

inline constexpr int kQueryNodes = 32768;
inline constexpr int kSliceIterations = 512;
inline constexpr std::size_t kMostQueued = 256;
inline constexpr auto kFrameBudget = std::chrono::milliseconds(2);
inline constexpr auto kScriptTimeout = std::chrono::seconds(2);

using Clock = std::chrono::steady_clock;

struct Request {
  std::optional<NpcOrder> order;
  std::int64_t id = 0;
  Clock::time_point deadline{};
  bool nearest = false;
  float from[3] = {};
  float to[3] = {};
  float reach = kNearReach;
};

enum class Phase { Initialize, Step, Finalize, Deliver };

// Search owns the stable storage passed to the native query. Each advance performs at most
// one stage, so even initialization, finalization and sending the answer share the frame budget.
template <class Search>
void advance_search(Search& search, const Request& request, Phase& phase) {
  const auto began = Clock::now();
  switch (phase) {
    case Phase::Initialize:
      phase = search.initialize(request);
      break;
    case Phase::Step: {
      const int before = search.path.iterations;
      const int limit = (std::min)(kSliceIterations, kQueryNodes - before);
      phase = search.step(limit);
      const int done = search.path.iterations - before;
      if (done < 0 || done > limit ||
          (phase == Phase::Step && (done == 0 || search.path.iterations >= kQueryNodes))) {
        search.path.status = Path::Status::Failed;
        phase = Phase::Deliver;
      }
      break;
    }
    case Phase::Finalize:
      search.finalize();
      phase = Phase::Deliver;
      break;
    case Phase::Deliver:
      return;
  }
  search.path.search_ms += std::chrono::duration<double, std::milli>(Clock::now() - began).count();
}

class Scheduler {
 public:
  // The only operation also called from the script thread. The lock protects admission and
  // queue changes. No game call or reply serialization runs under it.
  bool submit_script(Request request, Clock::time_point now) {
    std::lock_guard lock(mutex_);
    if (request.order || full()) {
      return false;
    }
    request.deadline = now + kScriptTimeout;
    scripts_.push_back(request);
    return true;
  }

  bool submit_npc(NpcOrder order, const float from[3], const float to[3]) {
    std::lock_guard lock(mutex_);
    if (const auto found = routes_.find(order.npc_id); found != routes_.end()) {
      const auto previous = found->second.order;
      if (previous == order) {
        return true;
      }
      // The counters can wrap. A delayed request must not displace a newer one.
      const auto difference = order.epoch == previous.epoch
                                  ? order.order_sequence - previous.order_sequence
                                  : order.epoch - previous.epoch;
      if (difference >= 0x80000000u) {
        return false;
      }
      cancel_locked(order.npc_id);
    }
    if (full()) {
      return false;
    }
    Request request;
    request.order = order;
    std::copy_n(from, 3, request.from);
    std::copy_n(to, 3, request.to);
    routes_.emplace(order.npc_id, Route{order, std::nullopt});
    npcs_.push_back(request);
    return true;
  }

  void cancel(std::uint32_t id) {
    std::lock_guard lock(mutex_);
    cancel_locked(id);
  }

  std::optional<Path> take(NpcOrder order) {
    const auto found = routes_.find(order.npc_id);
    if (found == routes_.end() || found->second.order != order || !found->second.path) {
      return std::nullopt;
    }
    std::lock_guard lock(mutex_);
    Path path = std::move(*found->second.path);
    routes_.erase(found);
    return path;
  }

  bool has_work() {
    std::lock_guard lock(mutex_);
    return active_ || !scripts_.empty() || !routes_.empty();
  }

  // Cancel without following any pointers into the departing world.
  std::deque<Request> reset() {
    std::lock_guard lock(mutex_);
    std::deque<Request> cancelled;
    cancelled.swap(scripts_);
    if (active_ && !active_->order) {
      cancelled.push_front(*active_);
    }
    active_.reset();
    npcs_.clear();
    routes_.clear();
    prefer_script_ = true;
    return cancelled;
  }

  template <class Search, class Reply, class Now>
  void frame(Search& search, Reply reply, Now now, Clock::time_point until) {
    while (true) {
      const auto time = now();
      if (time >= until) {
        return;
      }
      {
        std::lock_guard lock(mutex_);
        // The script caller has already timed out. Drop queued questions even during a long
        // NPC search, and never publish an answer left in Deliver past its deadline.
        if (!scripts_.empty() && time >= scripts_.front().deadline) {
          scripts_.pop_front();
          continue;
        }
        if (!active_) {
          if (scripts_.empty() && npcs_.empty()) {
            return;
          }
          const bool script = !scripts_.empty() && (prefer_script_ || npcs_.empty());
          auto& queue = script ? scripts_ : npcs_;
          active_ = queue.front();
          queue.pop_front();
          prefer_script_ = !script;
          phase_ = Phase::Initialize;
        }
      }
      advance(search, reply, time);
    }
  }

  // An explicit synchronous caller borrows the same query only after its current owner is
  // finished. Leave the waiting queues alone.
  template <class Search, class Reply>
  void finish_active(Search& search, Reply reply) {
    while (active_) {
      advance(search, reply, Clock::now());
    }
  }

 private:
  // An NPC owns one slot from submission through collection, including time spent waiting
  // for the simulator to check its current authority and intent.
  struct Route {
    NpcOrder order;
    std::optional<Path> path;
  };

  bool full() const {
    const bool active_script = active_ && !active_->order;
    return scripts_.size() + routes_.size() + active_script >= kMostQueued;
  }

  void cancel_locked(std::uint32_t id) {
    if (!routes_.erase(id)) {
      return;
    }
    if (active_ && active_->order && active_->order->npc_id == id) {
      active_.reset();
      return;
    }
    std::erase_if(npcs_, [id](const Request& request) { return request.order->npc_id == id; });
  }

  template <class Search, class Reply>
  void advance(Search& search, Reply& reply, Clock::time_point now) {
    if (!active_->order && now >= active_->deadline) {
      std::lock_guard lock(mutex_);
      active_.reset();
      return;
    }
    if (phase_ != Phase::Deliver) {
      advance_search(search, *active_, phase_);
      return;
    }
    if (!active_->order) {
      reply(*active_, search.path);
    }
    std::lock_guard lock(mutex_);
    if (active_->order) {
      routes_.at(active_->order->npc_id).path = std::move(search.path);
    }
    active_.reset();
  }

  std::mutex mutex_;
  std::deque<Request> scripts_;
  std::deque<Request> npcs_;
  std::optional<Request> active_;
  std::unordered_map<std::uint32_t, Route> routes_;
  Phase phase_ = Phase::Initialize;
  bool prefer_script_ = true;
};

}  // namespace kcds::runtime::world::navmesh_paths
