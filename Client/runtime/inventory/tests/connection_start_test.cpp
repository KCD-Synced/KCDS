#include "../connection_start.hpp"

#include "kcd2s/testkit.hpp"

using kcds::game_client::ConnectionStart;

KCD2S_TEST(connection_start, the_first_connection_starts_once) {
  ConnectionStart start;
  KCD2S_CHECK(start.begin(1));
  KCD2S_CHECK(!start.begin(1));
}

KCD2S_TEST(connection_start, a_rejoin_starts_again) {
  ConnectionStart start;
  KCD2S_CHECK(start.begin(1));
  KCD2S_CHECK(start.begin(2));
  KCD2S_CHECK(!start.begin(2));
  // A join given up before its world leaves a gap.
  KCD2S_CHECK(start.begin(5));
}
