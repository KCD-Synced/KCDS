#include "arrival.hpp"

#include "kcd2s/testkit.hpp"

using kcds::runtime::replicas::Arrival;
using kcds::runtime::replicas::ArrivingSkins;

namespace {

constexpr ArrivingSkins kFirstLook{true, true, 1};
constexpr ArrivingSkins kExchanging{true, false, 2};
constexpr ArrivingSkins kOwnersLook{true, true, 3};

}  // namespace

KCD2S_TEST(arrival, the_first_look_is_never_drawn_and_the_owners_is) {
  Arrival arrival;
  KCD2S_CHECK(!arrival.update(kFirstLook, 1000));
  KCD2S_CHECK(!arrival.update(kFirstLook, 1100));
  KCD2S_CHECK(!arrival.update(kExchanging, 1120));
  KCD2S_CHECK(!arrival.update(kExchanging, 1400));
  KCD2S_CHECK(!arrival.update(kOwnersLook, 1420));
  KCD2S_CHECK(!arrival.update(kOwnersLook, 1420 + Arrival::kStillMs - 1));
  KCD2S_CHECK(arrival.update(kOwnersLook, 1420 + Arrival::kStillMs));
  KCD2S_CHECK(!arrival.gave_up());
  KCD2S_CHECK(arrival.waited_ms() == 420 + Arrival::kStillMs);
}

KCD2S_TEST(arrival, a_piece_not_drawable_for_a_frame_starts_the_wait_again) {
  Arrival arrival;
  arrival.update(kFirstLook, 1000);
  arrival.update(kOwnersLook, 1100);
  KCD2S_CHECK(!arrival.update({true, false, 3}, 1200));
  KCD2S_CHECK(!arrival.update(kOwnersLook, 1300));
  KCD2S_CHECK(arrival.update(kOwnersLook, 1200 + Arrival::kStillMs));
}

KCD2S_TEST(arrival, a_body_that_needs_no_other_skins_waits_a_little_longer) {
  Arrival arrival;
  KCD2S_CHECK(!arrival.update(kOwnersLook, 1000));
  KCD2S_CHECK(!arrival.update(kOwnersLook, 1000 + Arrival::kStillUnchangedMs - 1));
  KCD2S_CHECK(arrival.update(kOwnersLook, 1000 + Arrival::kStillUnchangedMs));
}

KCD2S_TEST(arrival, a_body_not_dressed_yet_waits_but_not_for_ever) {
  Arrival arrival;
  KCD2S_CHECK(!arrival.update({false, true, 1}, 1000));
  KCD2S_CHECK(!arrival.update({false, true, 1}, 1000 + Arrival::kLongestMs - 1));
  KCD2S_CHECK(arrival.update({false, true, 1}, 1000 + Arrival::kLongestMs));
  KCD2S_CHECK(arrival.gave_up());
}

KCD2S_TEST(arrival, a_body_once_drawn_stays_drawn) {
  Arrival arrival;
  arrival.update(kOwnersLook, 1000);
  KCD2S_CHECK(arrival.update(kOwnersLook, 1000 + Arrival::kStillUnchangedMs));
  KCD2S_CHECK(arrival.update(kExchanging, 2000));
  KCD2S_CHECK(arrival.shown());
}
