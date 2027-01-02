#include "horse_seat.hpp"

#include <cmath>

namespace kcds::runtime::attach::horse_seat {

using animation::paired_start::compose;
using animation::paired_start::inverse;

Place offset_place(float right, float forward, float up, float yaw) {
  constexpr float kHalfDegree = 3.14159265f / 360.0f;
  Place place;
  place.q[2] = std::sin(yaw * kHalfDegree);
  place.q[3] = std::cos(yaw * kHalfDegree);
  place.t[0] = right;
  place.t[1] = forward;
  place.t[2] = up;
  return place;
}

Place seat_in_world(const Place& horse, const Place& rest, const Place& joint,
                    const Place& offset) {
  // The seat at rest, in the horse's axes: beside the joint, turned as the horse faces.
  Place at_rest = offset;
  for (int axis = 0; axis < 3; ++axis) {
    at_rest.t[axis] += rest.t[axis];
  }
  const Place moved = compose(joint, inverse(rest));
  return compose(horse, compose(moved, at_rest));
}

}  // namespace kcds::runtime::attach::horse_seat
