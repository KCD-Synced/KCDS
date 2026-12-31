// The surface of clothes at rest, and whether it lies over a place of the body.
//
// Plain math: any thread.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "../vectors.hpp"

namespace kcds::runtime::appearance::cut {

class ClothSurface {
 public:
  ClothSurface() = default;
  // `positions`: x y z of each vertex, `indices`: three vertices of each triangle, all in range.
  ClothSurface(std::vector<float> positions, std::vector<std::uint32_t> indices)
      : positions_(std::move(positions)), indices_(std::move(indices)) {
    if (indices_.size() < 3) {
      return;
    }
    low_ = positions_[indices_[0] * 3 + 2];
    float high = low_;
    for (const std::uint32_t vertex : indices_) {
      low_ = std::min(low_, positions_[vertex * 3 + 2]);
      high = std::max(high, positions_[vertex * 3 + 2]);
    }
    band_ = std::max(kBand, (high - low_) / float(kMostBands));
    bands_.resize(std::size_t((high - low_) / band_) + 1);
    for (std::uint32_t first = 0; first + 2 < indices_.size(); first += 3) {
      const auto [least, most] =
          std::minmax({positions_[indices_[first] * 3 + 2], positions_[indices_[first + 1] * 3 + 2],
                       positions_[indices_[first + 2] * 3 + 2]});
      for (std::size_t band = band_of(least); band <= band_of(most); ++band) {
        bands_[band].push_back(first);
      }
    }
  }

  // Where a line goes through the cloth: how far along the line, the triangle's first index, and
  // the shares its second and third corner have in the place.
  struct Crossing {
    float distance = 0.0f;
    std::uint32_t first = 0;
    float second_share = 0.0f;
    float third_share = 0.0f;
  };

  // The nearest cloth out from `place` along `normal`, of length 1, looked for from `from` to `to`
  // metres, of that which `counts` takes; nothing when there is none.
  template <class Counts>
  std::optional<Crossing> nearest(const Vector3& place, const Vector3& normal, float from, float to,
                                  const Counts& counts) const {
    if (bands_.empty()) {
      return std::nullopt;
    }
    const auto [least, most] =
        std::minmax({place[2] + normal[2] * from, place[2] + normal[2] * to});
    if (most < low_ || least > low_ + band_ * float(bands_.size())) {
      return std::nullopt;
    }
    std::optional<Crossing> found;
    for (std::size_t band = band_of(least); band <= band_of(most); ++band) {
      for (const std::uint32_t first : bands_[band]) {
        const std::optional<Crossing> at = crossing(first, place, normal);
        if (at && at->distance >= from && at->distance <= to &&
            (!found || at->distance < found->distance) && counts(*at)) {
          found = at;
        }
      }
    }
    return found;
  }

  // Only how far it is.
  std::optional<float> over(const Vector3& place, const Vector3& normal, float from,
                            float to) const {
    const auto found = nearest(place, normal, from, to, [](const Crossing&) { return true; });
    return found ? std::optional<float>(found->distance) : std::nullopt;
  }

  // The vertices of the triangle a crossing is in.
  std::array<std::uint32_t, 3> corners(const Crossing& at) const {
    return {indices_[at.first], indices_[at.first + 1], indices_[at.first + 2]};
  }

 private:
  // The triangles are kept by their height.
  static constexpr float kBand = 0.02f;
  static constexpr int kMostBands = 256;

  std::size_t band_of(float height) const {
    const float band = std::max((height - low_) / band_, 0.0f);
    return std::min(std::size_t(band), bands_.size() - 1);
  }

  Vector3 corner(std::uint32_t index) const {
    const std::size_t at = std::size_t(indices_[index]) * 3;
    return {positions_[at], positions_[at + 1], positions_[at + 2]};
  }

  // Where the line through `place` along `normal` goes through the triangle, from either side.
  std::optional<Crossing> crossing(std::uint32_t first, const Vector3& place,
                                   const Vector3& normal) const {
    const Vector3 origin = corner(first);
    const Vector3 one = minus(corner(first + 1), origin);
    const Vector3 other = minus(corner(first + 2), origin);
    const Vector3 beside = cross(normal, other);
    const float size = dot(one, beside);
    if (std::fabs(size) < 1e-12f) {
      return std::nullopt;
    }
    const Vector3 away = minus(place, origin);
    const float along_one = dot(away, beside) / size;
    const Vector3 turned = cross(away, one);
    const float along_other = dot(normal, turned) / size;
    if (along_one < 0.0f || along_other < 0.0f || along_one + along_other > 1.0f) {
      return std::nullopt;
    }
    return Crossing{dot(other, turned) / size, first, along_one, along_other};
  }

  std::vector<float> positions_;
  std::vector<std::uint32_t> indices_;
  float low_ = 0.0f;
  float band_ = kBand;
  std::vector<std::vector<std::uint32_t>> bands_;
};

}  // namespace kcds::runtime::appearance::cut
