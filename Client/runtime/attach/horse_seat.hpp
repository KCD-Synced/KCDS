// Where a player behind a horse's saddle sits (Horse.seatPassenger).
//
// The horse's skeleton has a joint the game seats riders on ("Rider"). The passenger's seat is a
// place beside that joint as it rests, in the horse's own axes, and it moves with the joint: with
// each step, jump and rearing of the horse. Every game works the seat out from the horse it shows.
#pragma once

#include "../animation/paired_start.hpp"

namespace kcds::runtime::attach::horse_seat {

using animation::paired_start::Place;

// The seat's place from the offset (right, forward, up, metres; yaw, degrees) of the order.
Place offset_place(float right, float forward, float up, float yaw);

// Where the seat is in the world: `horse` the body's place, `rest` and `joint` the rider joint at
// rest and now, both in the horse's space, and the seat's offset from the joint at rest.
Place seat_in_world(const Place& horse, const Place& rest, const Place& joint, const Place& offset);

}  // namespace kcds::runtime::attach::horse_seat
