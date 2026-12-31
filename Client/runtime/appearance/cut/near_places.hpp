// Places in space, and how near the nearest of them is to another.
//
// Plain math: any thread.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace kcds::runtime::appearance::cut {

class NearPlaces {
 public:
  using Place = std::array<float, 3>;

  NearPlaces() = default;
  // Finite places.
  NearPlaces(const std::vector<Place>& places) {
    if (places.empty()) {
      return;
    }
    low_ = places.front();
    Place high = low_;
    for (const Place& place : places) {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        low_[axis] = std::min(low_[axis], place[axis]);
        high[axis] = std::max(high[axis], place[axis]);
      }
    }
    const float longest = std::max({high[0] - low_[0], high[1] - low_[1], high[2] - low_[2]});
    cell_ = std::max(kCell, longest / kMostCells);
    for (std::size_t axis = 0; axis < 3; ++axis) {
      size_[axis] = int((high[axis] - low_[axis]) / cell_) + 1;
    }
    // The places in the order of their cells, and where each cell's begin.
    starts_.assign(std::size_t(size_[0]) * size_[1] * size_[2] + 1, 0);
    for (const Place& place : places) {
      ++starts_[cell_of(place) + 1];
    }
    for (std::size_t cell = 1; cell < starts_.size(); ++cell) {
      starts_[cell] += starts_[cell - 1];
    }
    places_.resize(places.size());
    std::vector<std::uint32_t> next = starts_;
    for (const Place& place : places) {
      places_[next[cell_of(place)]++] = place;
    }
  }

  bool empty() const {
    return places_.empty();
  }

  // The distance from `place` to the nearest of them, or `most` when none is nearer.
  float distance(const Place& place, float most) const {
    float nearest = most * most;
    if (places_.empty()) {
      return most;
    }
    std::array<int, 3> middle{};
    int rings = 0;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const float at = std::floor((place[axis] - low_[axis]) / cell_);
      const float reach = std::ceil(most / cell_);
      if (at + reach < 0.0f || at - reach > float(size_[axis])) {
        return most;
      }
      middle[axis] = int(at);
      rings = int(reach);
    }
    // Shell by shell; what lies beyond a shell is farther than its cells are wide.
    for (int ring = 0; ring <= rings; ++ring) {
      const float inside = float(ring - 1) * cell_;
      if (ring > 0 && inside * inside >= nearest) {
        break;
      }
      search(place, middle, ring, nearest);
    }
    return std::sqrt(nearest);
  }

 private:
  static constexpr float kCell = 0.04f;
  static constexpr float kMostCells = 48.0f;

  std::size_t index(int x, int y, int z) const {
    return (std::size_t(z) * size_[1] + y) * size_[0] + x;
  }

  std::size_t cell_of(const Place& place) const {
    std::array<int, 3> at{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      at[axis] = std::clamp(int((place[axis] - low_[axis]) / cell_), 0, size_[axis] - 1);
    }
    return index(at[0], at[1], at[2]);
  }

  // The cells `ring` steps from the middle one.
  void search(const Place& place, const std::array<int, 3>& middle, int ring,
              float& nearest) const {
    for (int z = std::max(middle[2] - ring, 0); z <= std::min(middle[2] + ring, size_[2] - 1);
         ++z) {
      const bool z_end = std::abs(z - middle[2]) == ring;
      for (int y = std::max(middle[1] - ring, 0); y <= std::min(middle[1] + ring, size_[1] - 1);
           ++y) {
        const bool whole_row = z_end || std::abs(y - middle[1]) == ring;
        const int step = whole_row || ring == 0 ? 1 : ring * 2;
        for (int x = middle[0] - ring; x <= middle[0] + ring; x += step) {
          if (x >= 0 && x < size_[0]) {
            look_in(index(x, y, z), place, nearest);
          }
        }
      }
    }
  }

  void look_in(std::size_t cell, const Place& place, float& nearest) const {
    for (std::uint32_t one = starts_[cell]; one < starts_[cell + 1]; ++one) {
      const float x = places_[one][0] - place[0];
      const float y = places_[one][1] - place[1];
      const float z = places_[one][2] - place[2];
      nearest = std::min(nearest, x * x + y * y + z * z);
    }
  }

  Place low_{};
  float cell_ = kCell;
  std::array<int, 3> size_{};
  std::vector<std::uint32_t> starts_;
  std::vector<Place> places_;
};

}  // namespace kcds::runtime::appearance::cut
