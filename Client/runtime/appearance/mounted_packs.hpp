// The packs our skins are mounted in, from when they are made until the game lets go of them.
//
// All packs in memory share one budget (assets/memory_paks), and a pack stays for some seconds
// after its skin was loaded. When many players arrive at once their skins would fill it, so the
// next one waits for room, and packs are closed earlier while there is little of it.
//
// Engine thread.
#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace kcds::runtime::appearance {

class MountedPacks {
 public:
  using Time = std::chrono::steady_clock::time_point;

  // Half of the budget, the rest is for the files of resources.
  static constexpr std::size_t kMostBytes = 256 * 1024 * 1024;
  // A loaded model can still be read by the streaming thread for a moment.
  static constexpr std::chrono::seconds kFreedAfter{10};
  static constexpr std::chrono::seconds kFreedEarly{2};

  struct Released {
    std::string pack;
    std::size_t bytes = 0;
    Time since;
    int tries = 0;
  };

  // Whether one more may be mounted now.
  bool room() const {
    return bytes_ < kMostBytes;
  }

  // `path` is the game path of the file in the pack.
  void add(const std::string& path, std::string pack, std::size_t bytes) {
    packs_[path] = {std::move(pack), bytes, {}};
    bytes_ += bytes;
  }

  // The file at `path` is loaded or not needed any more.
  void release(const std::string& path, Time now) {
    auto pack = packs_.extract(path);
    if (!pack.empty()) {
      pack.mapped().since = now;
      released_.push_back(std::move(pack.mapped()));
    }
  }

  // The next pack to close, if it is time for one.
  std::optional<Released> next(Time now) {
    const auto after = bytes_ > kMostBytes / 2 ? kFreedEarly : kFreedAfter;
    if (released_.empty() || now - released_.front().since < after) {
      return std::nullopt;
    }
    Released next = std::move(released_.front());
    released_.pop_front();
    bytes_ -= next.bytes;
    return next;
  }

  // The game still reads the pack: it is tried again later.
  void put_back(Released pack, Time now) {
    pack.since = now;
    bytes_ += pack.bytes;
    released_.push_back(std::move(pack));
  }

 private:
  std::unordered_map<std::string, Released> packs_;
  // In the order they were released.
  std::deque<Released> released_;
  std::size_t bytes_ = 0;
};

}  // namespace kcds::runtime::appearance
