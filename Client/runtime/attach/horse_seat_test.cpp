#include "horse_seat.hpp"
#include "kcd2s/testkit.hpp"

#include <cmath>

using namespace kcds::runtime::attach::horse_seat;

namespace {

bool near(float a, float b) {
  return std::fabs(a - b) < 1e-4f;
}

bool is_at(const Place& place, float x, float y, float z) {
  return near(place.t[0], x) && near(place.t[1], y) && near(place.t[2], z);
}

// The rider joint at rest, turned by its own modelling turn, as the game's joints are.
Place joint_at_rest() {
  Place rest = offset_place(0.0f, -0.5f, 1.5f, 90.0f);
  return rest;
}

}  // namespace

KCD2S_TEST(horse_seat, is_behind_the_saddle_of_a_standing_horse) {
  const Place offset = offset_place(0.0f, -0.4f, 0.1f, 0.0f);
  const Place rest = joint_at_rest();
  const Place horse = offset_place(10.0f, 20.0f, 5.0f, 0.0f);
  KCD2S_CHECK(is_at(seat_in_world(horse, rest, rest, offset), 10.0f, 19.1f, 6.6f));
}

KCD2S_TEST(horse_seat, turns_with_the_horse) {
  const Place offset = offset_place(0.0f, -0.4f, 0.1f, 0.0f);
  const Place rest = joint_at_rest();
  // A quarter to the left: behind the saddle is to the east.
  const Place horse = offset_place(10.0f, 20.0f, 5.0f, 90.0f);
  const Place seat = seat_in_world(horse, rest, rest, offset);
  KCD2S_CHECK(is_at(seat, 10.9f, 20.0f, 6.6f));
  KCD2S_CHECK(near(seat.q[2], horse.q[2]) && near(seat.q[3], horse.q[3]));
}

KCD2S_TEST(horse_seat, moves_with_the_joint) {
  const Place offset = offset_place(0.0f, -0.4f, 0.1f, 0.0f);
  const Place rest = joint_at_rest();
  Place joint = rest;
  joint.t[2] += 0.2f;
  const Place horse = offset_place(0.0f, 0.0f, 0.0f, 0.0f);
  KCD2S_CHECK(is_at(seat_in_world(horse, rest, joint, offset), 0.0f, -0.9f, 1.8f));
}
