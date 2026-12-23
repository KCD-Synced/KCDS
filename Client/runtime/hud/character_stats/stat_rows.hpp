// What a client resource sets on the inventory's character panel and the Player screen's list
// (Hud.setCharacterStats): the game's stats it hides, and the label and value it shows in a stat's
// place instead of the game's.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace kcds::runtime::hud::character_stats {

constexpr std::size_t kMostStats = 64;
constexpr std::size_t kMostLabelBytes = 64;
constexpr int kMostValue = 9999;

// A stat's place with a resource's label and value.
struct StatRow {
  std::string stat;
  std::string label;
  int value = 0;
  // The picture in the row's icon, an img:// address; empty for the game's own.
  std::string icon;
};

struct StatRows {
  // False while the game's own panel shows (nothing set, or set back to null).
  bool active = false;
  std::vector<std::string> hidden;
  std::vector<StatRow> shown;
};

// The inventory panel's rows and the Player screen list's. Without settings of its own the list
// follows the panel; with them (list_own) it has its own, which may be the game's (not active).
struct StatSettings {
  StatRows panel;
  bool list_own = false;
  StatRows list;
};

// The rows for the panel, or for the Player screen's list.
inline const StatRows& rows_for(const StatSettings& settings, bool player_screen) {
  if (player_screen && settings.list_own) {
    return settings.list;
  }
  return settings.panel;
}

// The stat name of a game row's id, which the game writes as "<number>:<name>" in the inventory
// and "<soul>:<name>" on the Player screen: what follows the last colon.
inline std::string_view stat_name(std::string_view id) {
  const std::size_t colon = id.rfind(':');
  if (colon == std::string_view::npos) {
    return id;
  }
  return id.substr(colon + 1);
}

// Whether the game's row of this id is hidden.
inline bool is_hidden(const StatRows& rows, std::string_view id) {
  const std::string_view name = stat_name(id);
  return std::any_of(rows.hidden.begin(), rows.hidden.end(),
                     [name](const std::string& hidden) { return hidden == name; });
}

// The resource's row for the game's row of this id, or nullptr.
inline const StatRow* shown_for(const StatRows& rows, std::string_view id) {
  const std::string_view name = stat_name(id);
  for (const StatRow& row : rows.shown) {
    if (row.stat == name) {
      return &row;
    }
  }
  return nullptr;
}

// A label as the panel takes it: at most kMostLabelBytes, cut before a UTF-8 sequence that does
// not fit.
inline std::string fitted_label(std::string_view label) {
  if (label.size() <= kMostLabelBytes) {
    return std::string(label);
  }
  std::size_t end = kMostLabelBytes;
  while (end > 0 && (static_cast<unsigned char>(label[end]) & 0xC0) == 0x80) {
    --end;
  }
  return std::string(label.substr(0, end));
}

// An icon address the panel's movie may load: an img:// or imgps:// address of the game's file
// system (a resource's shipped picture is mounted there first), nothing that climbs out of it.
constexpr std::size_t kMostIconBytes = 512;
inline bool icon_address(std::string_view address) {
  if (address.empty() || address.size() > kMostIconBytes ||
      address.find("..") != std::string_view::npos ||
      address.find('\\') != std::string_view::npos) {
    return false;
  }
  return address.rfind("img://", 0) == 0 || address.rfind("imgps://", 0) == 0;
}

// The game's own icon of a panel clip (soulProperty<clip>, ApseCharacter.gfx LoadStatsIcons and
// Enum.GetSoulPropertyIconName); empty for a clip of no player stat.
inline std::string game_icon(int clip) {
  static constexpr const char* kNames[] = {
      "health",          "rest",  "nourishment", "charisma", "speed",    "visibility",
      "conspicuousness", "noise", "strength",    "agility",  "vitality", "speech",
  };
  if (clip < 1 || clip > static_cast<int>(sizeof(kNames) / sizeof(kNames[0]))) {
    return {};
  }
  return std::string("img://Libs/UI/Textures/Icons/RPG/character_") + kNames[clip - 1] +
         "_icon.dds";
}

// Whether the clip's _url (as the movie reports it, with characters such as '_' escaped as %5F)
// names the picture of this address, case aside.
inline bool same_picture(std::string_view url, std::string_view address) {
  const auto hex = [](char digit) -> int {
    if (digit >= '0' && digit <= '9') {
      return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f') {
      return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F') {
      return digit - 'A' + 10;
    }
    return -1;
  };
  const auto lower = [](char letter) {
    return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
  };
  std::string decoded;
  decoded.reserve(url.size());
  for (std::size_t index = 0; index < url.size(); ++index) {
    if (url[index] == '%' && index + 2 < url.size() && hex(url[index + 1]) >= 0 &&
        hex(url[index + 2]) >= 0) {
      decoded += static_cast<char>(hex(url[index + 1]) * 16 + hex(url[index + 2]));
      index += 2;
    } else {
      decoded += url[index];
    }
  }
  if (decoded.size() != address.size()) {
    return false;
  }
  for (std::size_t index = 0; index < address.size(); ++index) {
    if (lower(decoded[index]) != lower(address[index])) {
      return false;
    }
  }
  return true;
}

inline int fitted_value(double value) {
  if (!(value > -kMostValue)) {
    return -kMostValue;
  }
  if (!(value < kMostValue)) {
    return kMostValue;
  }
  return static_cast<int>(value);
}

}  // namespace kcds::runtime::hud::character_stats
