// Winsock before Windows.h (see client_internal.hpp).
#include "../core/client_internal.hpp"

#include "carried_slave_hook.hpp"

#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "../crafting/station_clips.hpp"
#include "MinHook.h"
#include "body_carry.hpp"
#include "carried_slave.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace kcds::game_client {
namespace {

// C_MasterSlaveManager's slave database lookup: the master's actor, its animation object and the
// slave's entity; the database for the scope context, null for none.
using SlaveDatabase = void*(__fastcall*)(void* manager, int scope, void* master, void* master_anim,
                                         void* slave_entity);
SlaveDatabase original_slave_database = nullptr;
// The game's path normalizer the lookup hashes the character file name with (its vtable + 72
// returns a CryString), and the CryString release (its header is 12 bytes before the text).
void** path_util_slot = nullptr;
using NormalizePath = char**(__fastcall*)(void* self, char** out, const void* path);
constexpr std::size_t kNormalizePath = 72 / sizeof(void*);
using ReleaseString = void(__fastcall*)(void* header);
ReleaseString release_string = nullptr;
constexpr std::size_t kStringHeader = 12;

// The master class's table: a tree (MSVC std::multimap) at manager + 88 of master class id
// (node + 32) -> its slave list (node + 40), whose entries (+ 8 to + 16, 40 bytes each) hold the
// scope context name (+ 8), the database file (+ 16) and the slave's character file CRC (+ 32).
constexpr std::size_t kSlaveTable = 88;
constexpr std::size_t kNodeLeft = 0;
constexpr std::size_t kNodeParent = 8;
constexpr std::size_t kNodeRight = 16;
constexpr std::size_t kNodeNil = 25;
constexpr std::size_t kNodeKey = 32;
constexpr std::size_t kNodeValue = 40;
constexpr std::size_t kListBegin = 8;
constexpr std::size_t kListEnd = 16;
constexpr std::size_t kEntrySize = 40;
constexpr std::size_t kEntryDatabase = 16;
constexpr std::size_t kEntryCrc = 32;
// The master class id: the actor's class data (+ 1880), its id (+ 80).
constexpr std::size_t kActorClassData = 1880;
constexpr std::size_t kClassId = 80;
// An entity's id (+ 12), its character (vtable + 808 with slot 0) and the character's file
// (vtable + 88).
constexpr std::size_t kEntityId = 12;
constexpr std::size_t kEntityCharacter = 808 / sizeof(void*);
constexpr std::size_t kCharacterFile = 88 / sizeof(void*);
// No class has more than a handful of slave entries; a table past these is not read.
constexpr std::size_t kMaxNodes = 1024;
constexpr std::size_t kMaxEntries = 256;
// ...nor do all the classes together, nor a database file name past the longest path.
constexpr std::size_t kMaxTotalEntries = 2048;
constexpr std::size_t kMaxText = 260;

struct PlayerBody {
  std::uint32_t player = 0;
  bool female = false;
};
std::unordered_map<std::uint32_t, PlayerBody> player_bodies;

struct Entry {
  std::uint32_t class_id = 0;
  std::uint8_t* at = nullptr;
  std::string database;
};

// The game's memory is read through ReadProcessMemory: a table that malformed native memory points
// past its pages reads as missing, not as a fault in the middle of the game's lookup.
template <class T>
bool read_native(const void* at, T& value) {
  SIZE_T read = 0;
  return at && ReadProcessMemory(GetCurrentProcess(), at, &value, sizeof(T), &read) &&
         read == sizeof(T);
}

// A text the game holds by pointer, at most kMaxText characters of it.
std::string text_at(const char* text) {
  std::string result;
  for (std::size_t at = 0; text && at < kMaxText; ++at) {
    char letter = 0;
    if (!read_native(text + at, letter) || letter == '\0') {
      break;
    }
    result.push_back(letter);
  }
  return result;
}

// A tree node's link, null when the node or the link cannot be read; a node that cannot be read
// or whose nil flag is set ends the walk.
std::uint8_t* link(const std::uint8_t* node, std::size_t at) {
  std::uint8_t* target = nullptr;
  return node && read_native(node + at, target) ? target : nullptr;
}
bool nil(const std::uint8_t* node) {
  std::uint8_t flag = 1;
  return !node || !read_native(node + kNodeNil, flag) || flag != 0;
}
// The leftmost node under `node`, in at most kMaxNodes steps (a cycle in the links ends it).
std::uint8_t* leftmost(std::uint8_t* node) {
  for (std::size_t steps = 0; !nil(link(node, kNodeLeft)) && steps < kMaxNodes; ++steps) {
    node = link(node, kNodeLeft);
  }
  return node;
}

// Every class's slave entries, in table order.
std::vector<Entry> table_entries(void* manager) {
  std::vector<Entry> entries;
  std::uint8_t* head = nullptr;
  if (!read_native(static_cast<std::uint8_t*>(manager) + kSlaveTable, head) || !head) {
    return entries;
  }
  // In order: the leftmost node, then each successor, as the lookup's own walk.
  std::uint8_t* node = link(head, kNodeParent);
  if (nil(node)) {
    return entries;
  }
  node = leftmost(node);
  for (std::size_t visited = 0;
       !nil(node) && visited < kMaxNodes && entries.size() < kMaxTotalEntries; ++visited) {
    {
      std::uint32_t class_id = 0;
      auto* list = link(node, kNodeValue);
      auto* begin = list ? link(list, kListBegin) : nullptr;
      auto* end = list ? link(list, kListEnd) : nullptr;
      if (read_native(node + kNodeKey, class_id) && begin && end > begin &&
          std::size_t(end - begin) % kEntrySize == 0 &&
          std::size_t(end - begin) / kEntrySize <= kMaxEntries) {
        for (auto* entry = begin; entry < end && entries.size() < kMaxTotalEntries;
             entry += kEntrySize) {
          const char* database = nullptr;
          std::uint32_t crc = 0;
          // An entry whose database or CRC cannot be read is left out.
          if (read_native(entry + kEntryDatabase, database) &&
              read_native(entry + kEntryCrc, crc)) {
            entries.push_back({class_id, entry, text_at(database)});
          }
        }
      }
    }
    if (!nil(link(node, kNodeRight))) {
      node = leftmost(link(node, kNodeRight));
      continue;
    }
    std::uint8_t* parent = link(node, kNodeParent);
    for (std::size_t climbed = 0;
         !nil(parent) && node == link(parent, kNodeRight) && climbed < kMaxNodes; ++climbed) {
      node = parent;
      parent = link(node, kNodeParent);
    }
    node = parent;
  }
  return entries;
}
// The slave's character file and its CRC as the lookup hashes it (the game's normalized path).
bool character_crc(void* slave_entity, std::string& file, std::uint32_t& crc) {
  void* character =
      slot<void*(__fastcall*)(void*, int)>(slave_entity, kEntityCharacter)(slave_entity, 0);
  // The file name object the lookup hands the normalizer as it is (not a plain text pointer).
  const void* path =
      character ? slot<const void*(__fastcall*)(void*)>(character, kCharacterFile)(character)
                : nullptr;
  void* path_util = path_util_slot ? *path_util_slot : nullptr;
  if (!path || !path_util) {
    return false;
  }
  char* normalized = nullptr;
  slot<NormalizePath>(path_util, kNormalizePath)(path_util, &normalized, path);
  if (!normalized) {
    return false;
  }
  crc = kcds::runtime::carry::name_crc(normalized);
  file = normalized;
  if (release_string) {
    release_string(normalized - kStringHeader);
  }
  return true;
}

// Whether the bytes can be written: committed pages the process may write, not guarded.
bool writable_native(const void* at, std::size_t size) {
  MEMORY_BASIC_INFORMATION page{};
  if (!at || VirtualQuery(at, &page, sizeof(page)) != sizeof(page) || page.State != MEM_COMMIT ||
      (page.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0 ||
      (page.Protect &
       (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) {
    return false;
  }
  const auto begin = reinterpret_cast<std::uintptr_t>(at);
  const auto region_end = reinterpret_cast<std::uintptr_t>(page.BaseAddress) + page.RegionSize;
  return begin + size <= region_end;
}

// The game's lookup run with one entry's CRC and the carrier's class id put in its table, as its
// own key. Both are put back when the lookup returns or faults (the finally block runs as the fault
// unwinds), so the game's table is never left changed. Plain data only: a function with a
// __try holds no C++ objects.
void* lookup_with_entry(SlaveDatabase lookup, void* manager, int scope, void* master,
                        void* master_anim, void* slave_entity, std::uint32_t* crc_at,
                        std::uint32_t crc, std::uint32_t kept_crc, std::uint32_t* class_id_at,
                        std::uint32_t class_id, std::uint32_t kept_class_id) {
  void* found = nullptr;
  __try {
    *crc_at = crc;
    *class_id_at = class_id;
    found = lookup(manager, scope, master, master_anim, slave_entity);
  } __finally {
    *class_id_at = kept_class_id;
    *crc_at = kept_crc;
  }
  return found;
}
void* __fastcall hooked_slave_database(void* manager, int scope, void* master, void* master_anim,
                                       void* slave_entity) {
  // A stopped adapter touches no multiplayer state: the game's lookup runs alone.
  if (adapter_stopped()) {
    return original_slave_database
               ? original_slave_database(manager, scope, master, master_anim, slave_entity)
               : nullptr;
  }
  void* found = original_slave_database(manager, scope, master, master_anim, slave_entity);
  if (found || !manager || !master || !slave_entity) {
    return found;
  }
  std::uint32_t entity = 0;
  if (!read_native(static_cast<std::uint8_t*>(slave_entity) + kEntityId, entity)) {
    return found;
  }
  const auto body = player_bodies.find(entity);
  const bool player_body = body != player_bodies.end();
  // The master's corpse carry holds this body, or is picking a body up (its state 4, the body's
  // id maybe not stored yet).
  kcds::runtime::carry::CorpseCarryState carry;
  const bool held = kcds::runtime::carry::corpse_carry_state(master, carry) &&
                    (carry.entity == entity || (carry.state == 4 && carry.entity == 0));
  if (!player_body || !kcds::runtime::carry::find_slave_database(false, player_body, held)) {
    return found;
  }
  const std::uint32_t player = body->second.player;
  std::string file;
  std::uint32_t crc = 0;
  std::uint8_t* class_data = nullptr;
  read_native(static_cast<std::uint8_t*>(master) + kActorClassData, class_data);
  std::uint32_t class_id = 0;
  if (!class_data || !read_native(class_data + kClassId, class_id) ||
      !character_crc(slave_entity, file, crc)) {
    log("CARRY slave animation for the body of player=%u: its character file or the carrier's "
        "class unreadable, not slaved",
        player);
    return found;
  }
  auto* class_id_at = reinterpret_cast<std::uint32_t*>(class_data + kClassId);
  if (!writable_native(class_id_at, sizeof(*class_id_at))) {
    return found;
  }
  // Every class's entries: the carrier's own are tried first, then the other classes' (a carrier
  // whose class lists no carried body database borrows them; the class id is the lookup's key and
  // is set back right after the call).
  const std::vector<Entry> entries = table_entries(manager);
  std::vector<kcds::runtime::carry::SlaveEntry> listed;
  for (const Entry& entry : entries) {
    // Every entry stays listed, so an index of listed is one of entries.
    std::uint32_t entry_crc = 0;
    read_native(entry.at + kEntryCrc, entry_crc);
    listed.push_back({entry_crc, entry.database, entry.class_id});
  }
  // The carried clips the body's animation set has decide which databases fit it.
  void* character = kcds::runtime::crafting::clips::character_of(slave_entity);
  const bool as_female = kcds::runtime::carry::carry_as_female(
      body->second.female, kcds::runtime::crafting::clips::clip_id(character, "corpse_idle_s") >= 0,
      kcds::runtime::crafting::clips::clip_id(character, "corpse_idle_female_s") >= 0);
  for (std::size_t index : kcds::runtime::carry::slave_entry_order(listed, as_female, class_id)) {
    if (index >= entries.size()) {
      continue;
    }
    const Entry& entry = entries[index];
    auto* entry_crc = reinterpret_cast<std::uint32_t*>(entry.at + kEntryCrc);
    std::uint32_t kept_crc = 0;
    if (!read_native(entry_crc, kept_crc) || !writable_native(entry_crc, sizeof(*entry_crc))) {
      continue;
    }
    found = lookup_with_entry(original_slave_database, manager, scope, master, master_anim,
                              slave_entity, entry_crc, crc, kept_crc, class_id_at, entry.class_id,
                              class_id);
    if (found) {
      log("CARRY slave animation for the body of player=%u (%s, carried as a %s): %s", player,
          file.c_str(), as_female ? "woman" : "man", entry.database.c_str());
      return found;
    }
  }
  log("CARRY slave animation for the body of player=%u (%s): no carried body database fits, not "
      "slaved",
      player, file.c_str());
  return found;
}

}  // namespace

void begin_player_bodies() {
  player_bodies.clear();
}

void note_player_body(std::uint32_t entity, std::uint32_t player, bool female) {
  if (entity) {
    player_bodies[entity] = PlayerBody{player, female};
  }
}

void install_carried_slave() {
  void* lookup = resolve_unique("SlaveDatabase",
                                "48 8B C4 4C 89 48 20 4C 89 40 18 89 50 10 55 53 56 57 41 54 41 55 "
                                "41 56 41 57 48 8D 68 A9 48 81 EC 88 00 00 00 4C 8D 61 58 33 F6 "
                                "4D 8B E8 4C 8B F9");
  path_util_slot = static_cast<void**>(
      resolve_unique("SlavePathUtil",
                     "48 8B 3D ?? ?? ?? ?? 33 D2 49 8B CE 48 8B 07 48 8B 58 48 49 8B 06 FF 90 "
                     "28 03 00 00",
                     3, 7));
  release_string = reinterpret_cast<ReleaseString>(resolve_unique(
      "SlavePathRelease", "48 8B 4D AF 48 83 C1 F4 E8 ?? ?? ?? ?? 48 8B C6 EB 02", 9, 13));
  const bool hooked = lookup && path_util_slot &&
                      MH_CreateHook(lookup, reinterpret_cast<void*>(hooked_slave_database),
                                    reinterpret_cast<void**>(&original_slave_database)) == MH_OK &&
                      MH_EnableHook(lookup) == MH_OK;
  log("CARRY carried player's slave animation %s (string release %s)",
      hooked ? "installed" : "unavailable; carried players stay in their lying pose",
      release_string ? "found" : "missing");
}

}  // namespace kcds::game_client
