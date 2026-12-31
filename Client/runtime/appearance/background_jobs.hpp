// Jobs beside the frame, a few of a kind at a time. Engine thread, but for the jobs themselves.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <future>
#include <utility>
#include <vector>

#include "../loader_link/payload_link.hpp"

namespace kcds::runtime::appearance {

template <class Job>
bool is_done(const Job& job, std::chrono::seconds wait = std::chrono::seconds(0)) {
  return job.wait_for(wait) == std::future_status::ready;
}

// A second handle is kept until a job returns, so that dropping what it works for never destroys
// the last handle to a running async task, which would wait for it.
template <class Result>
class BackgroundJobs {
 public:
  explicit BackgroundJobs(const char* name, std::size_t most = 1) : name_(name), most_(most) {
  }

  // Lets go of what the finished ones made.
  void free_done() {
    std::erase_if(running_, [](const auto& job) { return is_done(job); });
  }

  // Whether no other one may start now.
  bool busy() {
    free_done();
    return running_.size() >= most_ || loader_link::stopping();
  }

  // Nothing when it could not be started. A job that throws gives an empty result.
  template <class Build>
  std::shared_future<Result> start(Build build) {
    if (!std::exchange(registered_, true)) {
      // The unload waited for the job's ThreadScope, so only its return can be left. A job that is
      // still at work keeps the client loaded.
      loader_link::on_unload(name_, [this] {
        return std::all_of(running_.begin(), running_.end(),
                           [](const auto& job) { return is_done(job, std::chrono::seconds(1)); });
      });
    }
    try {
      // A handle that cannot be kept would be the last one.
      running_.reserve(running_.size() + 1);
      running_.push_back(std::async(std::launch::async, [name = name_, build = std::move(build)] {
        try {
          const loader_link::ThreadScope scope(name);
          return build();
        } catch (...) {
          return Result{};
        }
      }));
    } catch (const std::exception&) {
      return {};
    }
    return running_.back();
  }

 private:
  const char* name_;
  std::size_t most_;
  std::vector<std::shared_future<Result>> running_;
  bool registered_ = false;
};

}  // namespace kcds::runtime::appearance
