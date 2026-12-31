#include "worn_bags.hpp"

#include <cstddef>
#include <unordered_map>

namespace kcds::runtime::appearance::worn_bags {
namespace {

constexpr std::size_t kGroups = 2568;
constexpr std::size_t kBagState = 2578;
constexpr std::size_t kPouchState = 2590;

// The field: known, and the state of each group.
constexpr std::int64_t kKnown = 1;
constexpr std::int64_t kPouch = 2;
constexpr std::int64_t kBag = 4;
constexpr std::int64_t kKnownBits = kKnown | kPouch | kBag;

SetGroup set_pouch = nullptr;
SetGroup set_bag = nullptr;
Logger log_line = nullptr;

std::uint8_t state_at(const void* actor, std::size_t offset) {
  return static_cast<const std::uint8_t*>(actor)[offset];
}

// The body of each replica that was told its owner's state.
struct Told {
  const void* actor = nullptr;
  const void* character = nullptr;
};
std::unordered_map<std::uint32_t, Told> replicas;

}  // namespace

bool install(SetGroup pouch, SetGroup bag, Logger logger) {
  set_pouch = pouch;
  set_bag = bag;
  log_line = logger;
  return pouch && bag;
}

std::int64_t capture(const void* actor) {
  if (!actor) {
    return 0;
  }
  return kKnown | (state_at(actor, kPouchState) ? kPouch : 0) |
         (state_at(actor, kBagState) ? kBag : 0);
}

void apply(std::uint32_t player, void* actor, const void* character, std::int64_t field) {
  if (!actor || !character || !set_pouch || !set_bag || (field & ~kKnownBits) != 0 ||
      !(field & kKnown)) {
    return;
  }
  Told& told = replicas[player];
  if (told.actor == actor && told.character == character && capture(actor) == field) {
    return;
  }
  told = {actor, character};
  const bool pouch = (field & kPouch) != 0;
  const bool bag = (field & kBag) != 0;
  void* groups = static_cast<std::uint8_t*>(actor) + kGroups;
  set_pouch(groups, pouch);
  set_bag(groups, bag);
  if (log_line) {
    log_line("APPEARANCE worn bags player=%u as its owner's: pouch=%d bag=%d", player, int(pouch),
             int(bag));
  }
}

void forget(std::uint32_t player) {
  replicas.erase(player);
}

}  // namespace kcds::runtime::appearance::worn_bags
