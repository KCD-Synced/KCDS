// The small sums on places and ways that the clothes and bodies need.
//
// Plain math: any thread.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace kcds::runtime::appearance {

using Vector3 = std::array<float, 3>;

inline float dot(const Vector3& a, const Vector3& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

inline Vector3 cross(const Vector3& a, const Vector3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

inline Vector3 minus(const Vector3& a, const Vector3& b) {
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

// `place` moved `by` times along `way`.
inline Vector3 moved(const Vector3& place, const Vector3& way, float by) {
  return {place[0] + way[0] * by, place[1] + way[1] * by, place[2] + way[2] * by};
}

inline float length_of(const Vector3& way) {
  return std::hypot(way[0], way[1], way[2]);
}

// Across a triangle, as long as twice its area.
inline Vector3 across(const Vector3& a, const Vector3& b, const Vector3& c) {
  return cross(minus(b, a), minus(c, a));
}

// The place of a vertex in a list of x y z.
inline Vector3 place_at(const std::vector<float>& places, std::size_t vertex) {
  return {places[vertex * 3], places[vertex * 3 + 1], places[vertex * 3 + 2]};
}

}  // namespace kcds::runtime::appearance
