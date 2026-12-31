// The points a cloth is simulated by (cloth.hpp), as they are in the world at one moment.
#pragma once

#include <array>
#include <vector>

namespace kcds::runtime::physical_props {

struct ClothPoint {
  std::array<float, 3> place{};
  // It lies against another body or the ground.
  bool touches = false;
};
using ClothPoints = std::vector<ClothPoint>;

}  // namespace kcds::runtime::physical_props
