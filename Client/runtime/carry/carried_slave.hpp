// The animation a player's body takes while a corpse carry holds it on the shoulder.
//
// The game's corpse carry hangs the body by animation, not by physics: the carrier's carry
// fragments (CorpseGrab, the carryCorpse locomotion, CorpsePut) have a SlaveChar scope, and the
// carry enslaves the body to the carrier (C_MasterSlaveManager, its vtable + 40) so that this
// scope plays on the body. The slave's animation database is looked up by the carrier's actor
// class and the body's character file: a table of (scope context, character file name CRC,
// database) per master class (C_MasterSlaveManager + 88). The table lists the NPCs' character
// files; a player's body is built from the player's own character file, which is not in it, so
// the lookup found nothing, the body was never slaved, and it stayed on the shoulder in its own
// lying pose, stiff (the legs straight out in front, the head down the back) on every screen.
//
// When the game finds no database for a player's body that the master's corpse carry holds, the
// client tries the master class's carried body databases in the order below (first those listed
// for the game's own skeleton of the gender of the body's clips, carry_as_female, as an NPC's body
// of that gender would get), each as if it were written for the body's character file: its CRC
// set to the body's for one call of the game's own lookup, which still checks the scope context
// and loads the database. A carrier class with no entries of its own borrows the other classes'
// the same way, for that one call. Nothing else is changed.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kcds::runtime::carry {

// The game's name CRC: CRC-32 (reflected, 0xEDB88320) of the text with A-Z lowered, as the slave
// lookup hashes a character file name and the action controller a context name.
inline std::uint32_t name_crc(std::string_view text) {
  static const std::array<std::uint32_t, 256> table = [] {
    std::array<std::uint32_t, 256> built{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t value = i;
      for (int bit = 0; bit < 8; ++bit) {
        value = (value & 1) ? (value >> 1) ^ 0xEDB88320u : value >> 1;
      }
      built[i] = value;
    }
    return built;
  }();
  std::uint32_t crc = 0xFFFFFFFFu;
  for (char c : text) {
    unsigned char byte = static_cast<unsigned char>(c);
    if (byte >= 'A' && byte <= 'Z') {
      byte = static_cast<unsigned char>(byte + 32);
    }
    crc = (crc >> 8) ^ table[(crc ^ byte) & 0xFF];
  }
  return ~crc;
}

// Whether the client looks for a slave database itself: the game found none, the slave is a
// player's body (the local player's or a replica), and the master's corpse carry holds it.
inline bool find_slave_database(bool game_found, bool player_body, bool held_by_master_carry) {
  return !game_found && player_body && held_by_master_carry;
}

// The game's own skeletons: an NPC's body is built on one of these, and the slave table lists
// the corpse carry's databases under their file names (a player's body has its own skeleton
// file, which the table does not list).
inline constexpr std::string_view kMaleSkeleton =
    "objects/characters/humans/male/skeleton/male.chr";
inline constexpr std::string_view kFemaleSkeleton =
    "objects/characters/humans/female/skeleton/female.chr";

// One slave table entry, as the order below sees it.
struct SlaveEntry {
  std::uint32_t crc = 0;
  std::string database;
  // The master class the entry is listed for.
  std::uint32_t class_id = 0;
};

// Whether a slave database poses a carried body of this gender: the carried body's ("relatedmale"
// or "relatedfemale") or the corpse's ("corps", with "female" in it for a woman, without for a
// man). Another slave database (a looted body's, an animal's) poses the body wrong.
inline bool carried_body_database(std::string name, bool female) {
  std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
  });
  if (name.find(female ? "relatedfemale" : "relatedmale") != std::string::npos) {
    return true;
  }
  const bool names_female = name.find("female") != std::string::npos;
  return name.find("corps") != std::string::npos && names_female == female;
}

// Whether a body is carried with the women's databases (their clips end in "_female_s"). A
// player's body plays the player's animation set, the male clips, also a woman's (her skeleton
// turns them to hers, animation/female_retarget.hpp): a female clip played on her would be turned
// as if it were male, and a clip her set lacks plays nothing. So a woman whose set has the male
// corpse clip is carried as a man; only a woman with the female clip and without the male one is
// carried as a woman.
inline bool carry_as_female(bool female, bool has_male_clip, bool has_female_clip) {
  return female && !has_male_clip && has_female_clip;
}

// The entries tried for a player's body of this gender, in order: only carried body databases;
// the carrier's own class's first, then the other classes' (a carrier whose class lists none, as
// may a player woman's, borrows them). Within each, first those listed for the game's own
// skeleton of that gender, in table order (the game takes the first of them whose scope context
// fits, so the body gets what an NPC's body of the same gender gets), then the others by name.
inline std::vector<std::size_t> slave_entry_order(const std::vector<SlaveEntry>& entries,
                                                  bool female, std::uint32_t carrier_class) {
  const std::uint32_t skeleton = name_crc(female ? kFemaleSkeleton : kMaleSkeleton);
  std::vector<std::size_t> order;
  for (int own = 1; own >= 0; --own) {
    for (int pass = 0; pass < 2; ++pass) {
      for (std::size_t i = 0; i < entries.size(); ++i) {
        if ((entries[i].class_id == carrier_class) == (own == 1) &&
            carried_body_database(entries[i].database, female) &&
            (entries[i].crc == skeleton) == (pass == 0)) {
          order.push_back(i);
        }
      }
    }
  }
  return order;
}

// Whether a carried player's body is given the living physics profile so that the carry's slave
// animation shows on it: its carry picks it up or carries it (state 4 or 5, not the put-down)
// and the body is still a ragdoll (profile 2) or a sleeping one (3). The game makes a knocked-out
// NPC's body living itself when its carry takes it from the game's own ragdoll action; a player's
// replica that the client kept out of that action (laid down by its owner's ragdoll pose, or put
// down by an earlier carry) stays a ragdoll, which drew the animated body as a stiff plank.
inline bool animate_carried_body(std::uint32_t carry_state, int profile) {
  return (carry_state == 4 || carry_state == 5) && (profile == 2 || profile == 3);
}

// Whether a carried player's body has its carry idle started again: its carry carries it
// (state 5) and it has gone without a clip on layer 0 for at least kSlaveClipGap seconds (between
// two of the carry's own clips there is none for a frame or two).
inline constexpr double kSlaveClipGap = 0.25;
inline bool restart_slave_clip(std::uint32_t carry_state, double empty_for, bool player_body) {
  return player_body && carry_state == 5 && empty_for >= kSlaveClipGap;
}

// Whether the local player's body's leftover carried action is ended: nothing holds the body,
// not for kStaleCarriedAfter seconds (the release ends it itself, a moment after the put-down),
// and the action still runs.
inline constexpr double kStaleCarriedAfter = 2.0;
inline bool end_stale_carried(bool held, double released_for, bool has_carried_action) {
  return !held && has_carried_action && released_for >= kStaleCarriedAfter;
}

}  // namespace kcds::runtime::carry
