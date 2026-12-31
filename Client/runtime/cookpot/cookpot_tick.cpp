// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "cookpot_tick.hpp"

#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "../core/level_check_turns.hpp"
#include "../core/log.hpp"
#include "../level/level_edits.hpp"
#include "../prefabs/game_prefabs.hpp"
#include "../props/prop_entity.hpp"
#include "kcd2s/integration/level_edits.hpp"
#include "kettle_state.hpp"
#include "pot_looks.hpp"

namespace kcds::game_client {
namespace {

namespace messages = kcd2s::integration;

bool shown_online = false;

// The fires the server holds (CookPot.setFire): the fireplace's level key -> lit.
// The fireplace's own behaviour still lights or puts out its fire (villagers stoking it, its burn
// out), so a held fire is told again every kHeldFireRetellMs.
std::map<std::uint64_t, bool> held_fires;
ULONGLONG fires_told_at = 0;
constexpr ULONGLONG kHeldFireRetellMs = 2000;
// The phase of each fireplace's pot as the server's last look has it: the fireplace's level key
// -> phase. Its kettle is told again with the held fires. The fireplace's behaviour empties the
// kettle and puts out the fire when its AI wakes up (the player coming near, the view back from
// the inventory) 24 game hours after the pot was last told full, and a game that joined a server
// whose clock is days ahead of the level's start is past that at once.
std::map<std::uint64_t, std::uint8_t> pot_phases;
constexpr std::size_t kMaxPotPhases = 4096;

// The latest look of each cauldron not in this world when it came, by its level EntityGuid. A pot
// a script placed (CookPot.spawn) is a prefab the client builds after its look may have come, so
// these looks are shown again whenever a prefab was built since.
std::map<std::uint64_t, messages::PotLook> unseen_looks;
constexpr std::size_t kMaxUnseenLooks = 4096;
std::uint64_t prefab_builds_seen = 0;

// The fireplaces found, by their level key: their entity ids. Finding them walks every entity of
// the level (about 10 ms in a town), so each is looked for once and then taken by its id.
std::map<std::uint64_t, std::uint32_t> fireplace_ids;
// One not in this world is looked for again when a prefab was built since, and this often.
ULONGLONG fireplaces_looked_at = 0;
std::uint64_t fireplace_builds_seen = 0;
constexpr ULONGLONG kFireplaceLookMs = 10000;
// The fireplaces still to be told in this round, a few a frame: each takes up to three messages.
std::deque<std::uint64_t> to_tell;
constexpr std::size_t kFireplacesToldPerFrame = 8;

void remember_fireplaces(const std::map<std::uint64_t, void*>& found) {
  for (const auto& [key, entity] : found) {
    fireplace_ids[key] = kcds::runtime::props::entity::id_of(entity);
  }
}

// The fireplace's entity, or null while it is not known. An id may have gone to another entity
// since, so the entity must still have the fireplace's key.
void* known_fireplace(std::uint64_t key) {
  const auto known = fireplace_ids.find(key);
  if (known == fireplace_ids.end()) {
    return nullptr;
  }
  void* entity = kcds::runtime::props::entity::by_id(known->second);
  if (kcds::runtime::level::entity_guid(entity) == key) {
    return entity;
  }
  fireplace_ids.erase(known);
  return nullptr;
}

// Looks for the fireplaces of the round that are not known, all in one walk.
void look_for_fireplaces() {
  std::vector<std::uint64_t> missing;
  for (const std::uint64_t key : to_tell) {
    if (!known_fireplace(key)) {
      missing.push_back(key);
    }
  }
  const ULONGLONG now = GetTickCount64();
  const std::uint64_t builds = kcds::runtime::prefabs::builds();
  const bool due = fireplaces_looked_at == 0 || builds != fireplace_builds_seen ||
                   now - fireplaces_looked_at >= kFireplaceLookMs;
  if (missing.empty() || !due) {
    return;
  }
  fireplaces_looked_at = now;
  fireplace_builds_seen = builds;
  remember_fireplaces(kcds::runtime::level::entities_by_guid(missing));
}

void tell_fireplace(std::uint64_t key) {
  namespace kettle = kcds::runtime::cookpot::kettle;
  void* fireplace = known_fireplace(key);
  if (!fireplace) {
    return;
  }
  const auto held = held_fires.find(key);
  // The kettle first: told full, the behaviour notes the cooking time; an empty pot under a fire
  // the server holds lit is told full and then empty, so its wake-up does not put the fire out.
  if (const auto pot = pot_phases.find(key); pot != pot_phases.end()) {
    const bool held_lit = held != held_fires.end() && held->second;
    if (held_lit && std::string(kettle::state_of_phase(pot->second)) != "full") {
      kettle::tell_cooked(fireplace);
    }
    kettle::tell(fireplace, pot->second);
  }
  if (held != held_fires.end()) {
    kettle::tell_fire(fireplace, held->second);
  }
}

// Every kHeldFireRetellMs a round of all held fires and pots begins, told over the next frames.
void tell_held_fires() {
  namespace level_checks = kcds::runtime::level_checks;
  const bool due = to_tell.empty() && !(held_fires.empty() && pot_phases.empty()) &&
                   GetTickCount64() - fires_told_at >= kHeldFireRetellMs;
  if (due && level_checks::turns().take(level_checks::Check::Fireplaces)) {
    fires_told_at = GetTickCount64();
    for (const auto& [key, phase] : pot_phases) {
      to_tell.push_back(key);
    }
    for (const auto& [key, lit] : held_fires) {
      if (pot_phases.count(key) == 0) {
        to_tell.push_back(key);
      }
    }
    look_for_fireplaces();
  }
  for (std::size_t told = 0; told < kFireplacesToldPerFrame && !to_tell.empty(); ++told) {
    tell_fireplace(to_tell.front());
    to_tell.pop_front();
  }
}

// A level EntityGuid (16 hex digits as the level files write it) as the entity system keys it.
std::uint64_t entity_key(std::uint64_t guid) {
  char digits[17] = {};
  std::snprintf(digits, sizeof(digits), "%016llx", static_cast<unsigned long long>(guid));
  std::uint64_t key = 0;
  messages::parse_level_edit_guid(digits, key);
  return key;
}

// The looks' cauldrons this level has, in their phases, and their fireplaces' kettles told the
// same fill (the game's meal check reads the kettle, kettle_state.hpp).
void show_looks(const messages::PotLooks& looks) {
  std::vector<std::uint64_t> keys;
  std::vector<std::uint64_t> fireplace_keys;
  keys.reserve(looks.looks.size());
  fireplace_keys.reserve(looks.looks.size());
  for (const messages::PotLook& look : looks.looks) {
    keys.push_back(entity_key(look.cauldron));
    if (look.fireplace != 0) {
      fireplace_keys.push_back(entity_key(look.fireplace));
    }
  }
  const auto found = kcds::runtime::level::entities_by_guid(keys);
  const auto fireplaces = kcds::runtime::level::entities_by_guid(fireplace_keys);
  remember_fireplaces(fireplaces);
  unsigned shown = 0;
  unsigned told = 0;
  for (std::size_t i = 0; i < looks.looks.size(); ++i) {
    const messages::PotLook& look = looks.looks[i];
    const auto entity = found.find(keys[i]);
    if (entity == found.end()) {
      if (unseen_looks.size() < kMaxUnseenLooks || unseen_looks.count(look.cauldron) != 0) {
        unseen_looks[look.cauldron] = look;
      }
      continue;
    }
    unseen_looks.erase(look.cauldron);
    const std::uint32_t id = kcds::runtime::props::entity::id_of(entity->second);
    if (kcds::runtime::cookpot::show(id, look.camp, look.phase)) {
      ++shown;
    }
    if (look.fireplace == 0) {
      continue;
    }
    const std::uint64_t fireplace_key = entity_key(look.fireplace);
    if (pot_phases.size() < kMaxPotPhases || pot_phases.count(fireplace_key) != 0) {
      pot_phases[fireplace_key] = look.phase;
    }
    const auto fireplace = fireplaces.find(fireplace_key);
    if (fireplace != fireplaces.end() &&
        kcds::runtime::cookpot::kettle::tell(fireplace->second, look.phase)) {
      ++told;
    }
    // The server's fire, held; the game's own again once the server hands it back.
    if (look.fire == messages::kPotFireOwn) {
      held_fires.erase(fireplace_key);
    } else {
      const bool lit = look.fire == messages::kPotFireLit;
      held_fires[fireplace_key] = lit;
      if (fireplace != fireplaces.end()) {
        kcds::runtime::cookpot::kettle::tell_fire(fireplace->second, lit);
      }
      log("POTS fireplace %016llx fire held %s", static_cast<unsigned long long>(look.fireplace),
          lit ? "lit" : "out");
    }
  }
  log("POTS %u of %zu looks shown here (%zu cauldrons found), %u kettles told", shown,
      looks.looks.size(), found.size(), told);
}

}  // namespace

// The server's looks of the pots in the local player's world go to the game's cauldrons; out of a
// server's world the game's own looks hold again.
void tick_cookpot_looks() {
  std::vector<messages::PotLooks> looks;
  bool online = false;
  {
    std::lock_guard<std::mutex> lock(network_mutex);
    online = client->peer().world_ready();
    looks = client->peer().take_pot_looks();
  }
  if (shown_online && !online) {
    kcds::runtime::cookpot::release_all();
    kcds::runtime::cookpot::kettle::forget_all();
    held_fires.clear();
    pot_phases.clear();
    unseen_looks.clear();
    fireplace_ids.clear();
    fireplaces_looked_at = 0;
    to_tell.clear();
  }
  shown_online = online;
  for (const messages::PotLooks& batch : looks) {
    show_looks(batch);
  }
  const std::uint64_t builds = kcds::runtime::prefabs::builds();
  if (online && builds != prefab_builds_seen && !unseen_looks.empty()) {
    messages::PotLooks again;
    for (const auto& [cauldron, look] : unseen_looks) {
      again.looks.push_back(look);
    }
    show_looks(again);
  }
  prefab_builds_seen = builds;
  if (online) {
    tell_held_fires();
  }
}

}  // namespace kcds::game_client
