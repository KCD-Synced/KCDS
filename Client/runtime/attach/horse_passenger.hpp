// The bodies of players who sit behind a horse's saddle (Horse.seatPassenger), WHGame 1.5.5.
//
// The body is put on its seat (horse_seat.hpp) every frame and hangs from the horse in between
// (CEntity::AttachChild, by way of an empty entity), as a cart's riders hang from the cart: the
// horse moves it in the same update, so it does not trail behind a galloping horse.
//
// Engine thread.
#pragma once

#include <cstdint>

#include "horse_seat.hpp"
#include "kcd2s/integration/player_attach.hpp"

namespace kcds::runtime::attach::horse_passenger {

struct Natives {
  void* attach_child = nullptr;  // CEntity::AttachChild
  // The body of a horse of the server in this game, null when it is not here.
  void* (*horse_entity)(std::uint32_t horse) = nullptr;
  // The local player asks to get down from that horse.
  void (*ask_to_leave)(std::uint32_t horse) = nullptr;
};

void install(const Natives& natives);

// Where the passenger of this order sits now; false while the horse is not here.
bool seat_of(const kcd2s::integration::PlayerAttach& order, horse_seat::Place& seat);

// Hangs the body from the order's horse; nothing while it hangs there already.
void hang(void* body, const kcd2s::integration::PlayerAttach& order);

// Takes the body off whatever it hangs from, its place in the world kept.
void let_go(void* body);

// Whether the body hangs from this horse's entity.
bool hangs_from(void* body, void* horse);

// The horse's entity is going: what its passenger hung from goes too. Let the body go first.
void horse_gone(void* horse);

// Free ground beside the horse the body sits on: to its left, its right or behind it. Where the
// horse stands when there is none.
horse_seat::Place ground_beside(const horse_seat::Place& seat);

// Sends the local player's wish to get down.
void ask_to_leave(std::uint32_t horse);

}  // namespace kcds::runtime::attach::horse_passenger
