#include "interior_rooms.hpp"

#include <algorithm>
#include <cstddef>

namespace kcds::runtime::prefabs::rooms {
namespace {

// a * b of quaternions (x, y, z, w).
void multiply(const float a[4], const float b[4], float out[4]) {
  out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
  out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
  out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
  out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

// The point turned by the quaternion (x, y, z, w).
void rotate(const float q[4], const float point[3], float out[3]) {
  const float vector[4] = {point[0], point[1], point[2], 0.0f};
  const float conjugate[4] = {-q[0], -q[1], -q[2], q[3]};
  float half[4] = {};
  float full[4] = {};
  multiply(q, vector, half);
  multiply(half, conjugate, full);
  out[0] = full[0];
  out[1] = full[1];
  out[2] = full[2];
}

bool is_space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

}  // namespace

Room place(const Area& area, const float at[3], const float turn[4]) {
  Room room;
  if (area.points.size() < 3) {
    return room;
  }
  // The area's place in the world: the prefab's place plus the area's place turned with it.
  float offset[3] = {};
  rotate(turn, area.position, offset);
  const float origin[3] = {at[0] + offset[0], at[1] + offset[1], at[2] + offset[2]};
  float area_turn[4] = {};
  multiply(turn, area.rotation, area_turn);
  bool first = true;
  for (const auto& point : area.points) {
    const float local[3] = {point[0], point[1], point[2]};
    float turned[3] = {};
    rotate(area_turn, local, turned);
    const float world[3] = {origin[0] + turned[0], origin[1] + turned[1], origin[2] + turned[2]};
    room.outline.push_back({world[0], world[1]});
    if (first) {
      room.bottom = world[2];
      room.top = world[2];
      first = false;
    } else {
      room.bottom = std::min(room.bottom, world[2]);
      room.top = std::max(room.top, world[2]);
    }
  }
  room.top += area.height;
  return room;
}

bool inside(const Room& room, const float point[3]) {
  if (room.outline.size() < 3) {
    return false;
  }
  if (point[2] < room.bottom - kFeetBelowFloor || point[2] > room.top) {
    return false;
  }
  // Even-odd: a ray along +x from the point crosses the outline an odd number of times.
  bool crossed = false;
  const std::size_t count = room.outline.size();
  for (std::size_t index = 0, previous = count - 1; index < count; previous = index++) {
    const auto& a = room.outline[index];
    const auto& b = room.outline[previous];
    const bool spans = (a[1] > point[1]) != (b[1] > point[1]);
    if (!spans) {
      continue;
    }
    const float x_at = a[0] + (point[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
    if (point[0] < x_at) {
      crossed = !crossed;
    }
  }
  return crossed;
}

std::vector<std::string> labels(const std::string& text) {
  std::vector<std::string> found;
  std::size_t start = 0;
  while (start <= text.size()) {
    std::size_t end = text.find(';', start);
    if (end == std::string::npos) {
      end = text.size();
    }
    std::size_t first = start;
    std::size_t last = end;
    while (first < last && is_space(text[first])) {
      ++first;
    }
    while (last > first && is_space(text[last - 1])) {
      --last;
    }
    if (last > first) {
      found.push_back(text.substr(first, last - first));
    }
    start = end + 1;
  }
  return found;
}

}  // namespace kcds::runtime::prefabs::rooms
