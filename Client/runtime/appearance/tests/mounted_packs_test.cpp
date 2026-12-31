#include "../mounted_packs.hpp"

#include <cassert>
#include <chrono>
#include <string>

using kcds::runtime::appearance::MountedPacks;
using namespace std::chrono_literals;

namespace {

constexpr std::size_t kMiB = 1024 * 1024;

void a_pack_is_closed_some_seconds_after_it_was_released() {
  MountedPacks packs;
  const MountedPacks::Time start{};
  packs.add("a.skin", "pack a", kMiB);
  assert(!packs.next(start + 60s));
  packs.release("a.skin", start);
  packs.release("unknown.skin", start);
  assert(!packs.next(start + 9s));
  const auto closed = packs.next(start + 10s);
  assert(closed && closed->pack == "pack a");
  assert(!packs.next(start + 60s));
}

void a_crowd_waits_for_room_and_gets_it_sooner() {
  MountedPacks packs;
  const MountedPacks::Time start{};
  int mounted = 0;
  while (packs.room()) {
    const std::string path = std::to_string(mounted++);
    packs.add(path, "pack " + path, kMiB);
    packs.release(path, start);
  }
  assert(mounted == 256);
  assert(!packs.next(start + 1s));
  assert(packs.next(start + 2s));
  assert(packs.room());
  int closed = 1;
  while (packs.next(start + 2s)) {
    ++closed;
  }
  // With enough room again the others stay their whole time.
  assert(closed == 128);
  assert(packs.next(start + 10s));
}

void a_pack_the_game_still_reads_counts_until_it_is_closed() {
  MountedPacks packs;
  const MountedPacks::Time start{};
  packs.add("a.skin", "pack a", MountedPacks::kMostBytes);
  packs.release("a.skin", start);
  auto kept = packs.next(start + 2s);
  assert(kept && packs.room());
  packs.put_back(*kept, start + 2s);
  assert(!packs.room() && !packs.next(start + 3s));
  assert(packs.next(start + 4s) && packs.room());
}

}  // namespace

int main() {
  a_pack_is_closed_some_seconds_after_it_was_released();
  a_crowd_waits_for_room_and_gets_it_sooner();
  a_pack_the_game_still_reads_counts_until_it_is_closed();
}
