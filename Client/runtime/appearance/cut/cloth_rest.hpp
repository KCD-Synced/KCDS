// When a piece of cloth that was let go has landed and when it has come to rest, from the places of
// its simulated points looked at from time to time.
//
// By the points themselves, not by the clock: at a low frame rate the game's physics runs slower
// than time does.
//
// Plain math, no game calls: any thread.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>

#include "../../physical_props/cloth_points.hpp"

namespace kcds::runtime::appearance::cut {

class ClothRest {
 public:
  // From one look to the next (seconds).
  static constexpr double kLookSeconds = 0.05;

  bool due(double now) const {
    return !looked_at_ || now - *looked_at_ >= kLookSeconds;
  }

  // The cloth as it is `now`, when a look is due.
  void look(physical_props::ClothPoints points, double now) {
    if (looked_at_ && !points.empty() && points.size() == before_.size()) {
      const auto seconds = float(now - *looked_at_);
      if (!landed_at_ && touching(points) && slower(points, kLandedSpeed * seconds)) {
        landed_at_ = now;
      } else if (landed_at_ && slower(points, kRestSpeed * seconds)) {
        rests_ = true;
      }
    }
    before_ = std::move(points);
    looked_at_ = now;
  }

  std::optional<double> landed_at() const {
    return landed_at_;
  }
  bool rests() const {
    return rests_;
  }

 private:
  // Metres in a second. Tuned in the game: a skirt falls faster until it lies on the ground, and
  // its points tremble on below the second one for ever.
  static constexpr float kLandedSpeed = 0.7f;
  static constexpr float kRestSpeed = 0.1f;

  // At least half of it lies on something. Cloth on its way down touches with its edge only.
  static bool touching(const physical_props::ClothPoints& points) {
    const auto count = std::count_if(points.begin(), points.end(),
                                     [](const auto& point) { return point.touches; });
    return std::size_t(count) * 2 >= points.size();
  }

  // Nine of ten points moved less than `way` metres since the last look.
  bool slower(const physical_props::ClothPoints& points, float way) const {
    std::size_t slow = 0;
    for (std::size_t point = 0; point < points.size(); ++point) {
      const auto& here = points[point].place;
      const auto& there = before_[point].place;
      slow += std::hypot(here[0] - there[0], here[1] - there[1], here[2] - there[2]) < way ? 1 : 0;
    }
    return slow * 10 >= points.size() * 9;
  }

  physical_props::ClothPoints before_;
  std::optional<double> looked_at_;
  std::optional<double> landed_at_;
  bool rests_ = false;
};

}  // namespace kcds::runtime::appearance::cut
