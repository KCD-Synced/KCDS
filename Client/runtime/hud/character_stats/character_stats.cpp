#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "character_stats.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../../native_ui/native_ui.hpp"
#include "MinHook.h"
#include "kcd2s/integration/script_channel.hpp"
#include "stat_rows.hpp"

namespace kcds::runtime::hud::character_stats {
namespace {

namespace sdk = kcd2s::sdk;

// A row object (C_UIFlashCharacterSoulProperty): its id "<number>:<stat>" and label (CryStrings),
// the stat's levels and the shown comparison's, and whether a higher level is worse.
constexpr std::size_t kRowId = 8;
constexpr std::size_t kRowLabel = 16;
// The value as text, which the screen shows for the derived stats (speed, noise and the like),
// and the shown comparison's.
constexpr std::size_t kRowValueTexts[] = {24, 32};
constexpr std::size_t kRowLevels[] = {40, 44, 48, 52};
constexpr std::size_t kRowInverted = 56;
constexpr char kPanelArray[] = "SoulProperties";
// The Player screen's list (Attributes, Derived) gets its rows in an array the game spells
// "SoulPropetries", as C_UIFlashListSoulProperty objects: the same id and label, then the level and
// what buffs add to it, which the list shows as "(+n)" in the colour after it.
constexpr char kPlayerScreenArray[] = "SoulPropetries";
constexpr std::size_t kListRowLevel = 48;
constexpr std::size_t kListRowBonus = 52;
constexpr std::size_t kListRowBonusColour = 56;

// A shared_ptr of a row: the object and its control block.
struct RowRef {
  void* object;
  void* control;
};
struct RowList {
  RowRef* begin;
  RowRef* end;
  RowRef* capacity;
};

using SetArray = std::int64_t(__fastcall*)(void* screen, const char* const* name,
                                           const RowList* rows);
using CallScreen = char(__fastcall*)(void* screen, const char* const* name);

// The screen's call that lays the rows out, and its element instance (screen + 72).
constexpr char kPanelCall[] = "SetSoulProperties";
constexpr std::size_t kScreenElement = 72;
// The stats' clips (soulProperty<n>), each column top to bottom (ApseCharacter.gfx).
constexpr char kClipPrefix[] = "_root.main.stats.soulProperties.soulProperty";
struct StatClip {
  const char* stat;
  int clip;
};
constexpr StatClip kColumns[2][6] = {
    {{"speech", 12}, {"charisma", 4}, {"rsb", 5}, {"con", 7}, {"noi", 8}, {"evi", 6}},
    {{"strength", 9},
     {"agility", 10},
     {"vitality", 11},
     {"health", 1},
     {"exhaust", 2},
     {"hunger", 3}},
};

Logger log_line = nullptr;
Natives natives;
SetArray original_set_array = nullptr;
CallScreen original_call_screen = nullptr;

// The character panels' refresh (vtable slot 19) builds the panel's rows again from the stats and
// hands them over. The inventory's panel is a C_UIShopCharacter, whose refresh reads the soul
// afresh (the Player screen's C_UIApseCharacter refills from a copy it keeps): a refresh of only
// the latter was hooked, never called in the inventory, and a change showed only after the
// inventory was opened again. The last panel the game refreshed, which of the two it is and its
// vtable then (a panel freed and made anew has another), while a game screen stays open (engine
// thread), and whether a setting came since that it has not shown.
constexpr std::size_t kPanelKinds = 2;
using Refresh = std::int64_t(__fastcall*)(void* panel);
Refresh original_refreshes[kPanelKinds] = {};
void* open_panel = nullptr;
const void* open_vtable = nullptr;
std::size_t open_kind = 0;
std::atomic<bool> refresh_wanted{false};
// When the panel is filled again after the player's stats changed (steady clock milliseconds, 0
// for none), and how long after the change: an eaten item's effects take a few frames.
std::atomic<std::int64_t> refresh_at{0};
constexpr std::int64_t kRefreshAfterChangeMs = 400;

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

std::mutex rows_mutex;
StatSettings wanted;
bool logged_rows = false;
// Where the screen put each clip of an element before this module moved any (engine thread).
void* homes_element = nullptr;
std::map<int, native_ui::ClipPlace> homes;

template <class T>
T& field(void* object, std::size_t offset) {
  return *reinterpret_cast<T*>(static_cast<std::uint8_t*>(object) + offset);
}

const char* text_of(void* object, std::size_t offset) {
  const char* text = field<char*>(object, offset);
  return text ? text : "";
}

// Each screen's rows once in the log, for the stat names a resource hides or sets.
void log_game_rows(const RowList& rows, bool player_screen) {
  static bool logged_player_screen = false;
  bool& logged = player_screen ? logged_player_screen : logged_rows;
  if (!log_line || logged) {
    return;
  }
  logged = true;
  std::string line;
  for (const RowRef* row = rows.begin; row != rows.end; ++row) {
    if (!row->object) {
      continue;
    }
    line += " ";
    line += text_of(row->object, kRowId);
    line += "=";
    line += text_of(row->object, kRowLabel);
  }
  log_line("HUD character stats: the game's %s rows%s",
           player_screen ? "Player screen" : "inventory panel", line.c_str());
}

void show(void* object, const StatRow& row) {
  natives.string_assign(&field<char*>(object, kRowLabel), row.label.c_str());
  const std::string value = std::to_string(row.value);
  for (const std::size_t text : kRowValueTexts) {
    natives.string_assign(&field<char*>(object, text), value.c_str());
  }
  for (const std::size_t level : kRowLevels) {
    field<std::int32_t>(object, level) = row.value;
  }
  field<bool>(object, kRowInverted) = false;
}

// The same for a row of the Player screen's list.
void show_in_list(void* object, const StatRow& row) {
  natives.string_assign(&field<char*>(object, kRowLabel), row.label.c_str());
  field<std::int32_t>(object, kListRowLevel) = row.value;
  field<std::int32_t>(object, kListRowBonus) = 0;
  field<std::int32_t>(object, kListRowBonusColour) = 0;
}

std::int64_t __fastcall hooked_set_array(void* screen, const char* const* name,
                                         const RowList* rows) {
  if (!name || !*name || !rows) {
    return original_set_array(screen, name, rows);
  }
  const bool panel = std::strcmp(*name, kPanelArray) == 0;
  const bool player_screen = std::strcmp(*name, kPlayerScreenArray) == 0;
  if (!panel && !player_screen) {
    return original_set_array(screen, name, rows);
  }
  log_game_rows(*rows, player_screen);
  StatRows set;
  {
    std::lock_guard<std::mutex> lock(rows_mutex);
    set = rows_for(wanted, player_screen);
  }
  if (!set.active) {
    return original_set_array(screen, name, rows);
  }
  std::vector<RowRef> shown;
  for (const RowRef* row = rows->begin; row != rows->end; ++row) {
    if (!row->object) {
      shown.push_back(*row);
      continue;
    }
    const char* id = text_of(row->object, kRowId);
    if (is_hidden(set, id)) {
      continue;
    }
    if (const StatRow* own = shown_for(set, id)) {
      if (player_screen) {
        show_in_list(row->object, *own);
      } else {
        show(row->object, *own);
      }
    }
    shown.push_back(*row);
  }
  RowList list{shown.data(), shown.data() + shown.size(), shown.data() + shown.size()};
  return original_set_array(screen, name, &list);
}

std::string clip_name(int clip) {
  return kClipPrefix + std::to_string(clip);
}

// The panel's clips after the screen laid its rows out: a hidden stat's clip away, icon and all,
// and the clips below it in its column up into the places above. With nothing hidden every clip
// goes back where the screen put it.
void arrange(void* element, const StatRows& set) {
  const bool hiding = set.active && !set.hidden.empty();
  if (!element) {
    return;
  }
  if (element != homes_element) {
    if (!hiding) {
      return;
    }
    homes_element = element;
    homes.clear();
  }
  for (const auto& column : kColumns) {
    constexpr int kRows = static_cast<int>(sizeof(column) / sizeof(column[0]));
    native_ui::ClipPlace slots[kRows];
    for (int row = 0; row < kRows; ++row) {
      auto home = homes.find(column[row].clip);
      if (home == homes.end()) {
        native_ui::ClipPlace place;
        if (!native_ui::element_clip(element, clip_name(column[row].clip), place)) {
          return;
        }
        home = homes.emplace(column[row].clip, place).first;
      }
      slots[row] = home->second;
    }
    int next = 0;
    for (int row = 0; row < kRows; ++row) {
      native_ui::ClipPlace place = slots[row];
      if (hiding && is_hidden(set, column[row].stat)) {
        place.visible = false;
      } else {
        place.x = slots[next].x;
        place.y = slots[next].y;
        ++next;
      }
      native_ui::place_element_clip(element, clip_name(column[row].clip), place);
    }
  }
}

// Whether a resource's icon was put on the panel since it last showed only the game's: the game's
// icons are then loaded back where a row lost its own (the movie loads them only when it starts).
bool icons_changed = false;

// The rows' icons on the panel the game just filled, its own element (screen + 72) and not a copy
// found by the element's name: a stat set with an icon gets that picture, every other row the
// game's own back where it shows another. A clip whose _url already names the picture is left
// alone, so a refresh does not reload it (and the row's icon does not blink).
void place_icons(void* element, const StatRows& set) {
  if (!element) {
    return;
  }
  bool any = false;
  if (set.active) {
    for (const StatRow& row : set.shown) {
      any = any || !row.icon.empty();
    }
  }
  if (!any && !icons_changed) {
    return;
  }
  int loaded = 0;
  for (const auto& column : kColumns) {
    for (const StatClip& clip : column) {
      const StatRow* own = set.active ? shown_for(set, clip.stat) : nullptr;
      const std::string picture = own && !own->icon.empty() ? own->icon : game_icon(clip.clip);
      const std::string icon = clip_name(clip.clip) + ".icon";
      std::string url;
      if (picture.empty() || !native_ui::element_clip_url(element, icon, url) ||
          same_picture(url, picture)) {
        continue;
      }
      if (native_ui::load_into_element_clip(element, icon, picture)) {
        ++loaded;
      }
    }
  }
  icons_changed = any;
  static int logged = 0;
  if (log_line && loaded > 0 && logged < 10) {
    ++logged;
    log_line("HUD character stats: %d row icon(s) loaded on the panel", loaded);
  }
}

char __fastcall hooked_call_screen(void* screen, const char* const* name) {
  const char result = original_call_screen(screen, name);
  if (screen && name && *name && std::strcmp(*name, kPanelCall) == 0) {
    StatRows set;
    {
      std::lock_guard<std::mutex> lock(rows_mutex);
      set = wanted.panel;
    }
    void* element = field<void*>(screen, kScreenElement);
    arrange(element, set);
    place_icons(element, set);
  }
  return result;
}

std::vector<StatRow> rows_of(const sdk::Value* list) {
  std::vector<StatRow> rows;
  if (!list || list->tag() != sdk::Tag::Array) {
    return rows;
  }
  for (const sdk::Value& entry : list->as_array()) {
    if (rows.size() >= kMostStats) {
      break;
    }
    const sdk::Value* stat = kcd2s::integration::script_field(entry, "stat");
    const sdk::Value* label = kcd2s::integration::script_field(entry, "label");
    const sdk::Value* value = kcd2s::integration::script_field(entry, "value");
    if (!stat || stat->tag() != sdk::Tag::Str || !label || label->tag() != sdk::Tag::Str) {
      continue;
    }
    StatRow row;
    row.stat = stat->as_str();
    row.label = fitted_label(label->as_str());
    if (value && value->tag() == sdk::Tag::Int) {
      row.value = fitted_value(static_cast<double>(value->as_int()));
    } else if (value && value->tag() == sdk::Tag::Double) {
      row.value = fitted_value(value->as_double());
    }
    const sdk::Value* icon = kcd2s::integration::script_field(entry, "icon");
    if (icon && icon->tag() == sdk::Tag::Str && icon_address(icon->as_str())) {
      row.icon = icon->as_str();
    }
    rows.push_back(std::move(row));
  }
  return rows;
}

}  // namespace

template <std::size_t Kind>
std::int64_t __fastcall hooked_refresh(void* panel) {
  open_panel = panel;
  open_vtable = panel ? *static_cast<const void* const*>(panel) : nullptr;
  open_kind = Kind;
  return original_refreshes[Kind](panel);
}

// The panels' refreshes hooked (Natives::refreshes); false when neither is there.
bool hook_refresh() {
  void* const hooks[kPanelKinds] = {reinterpret_cast<void*>(&hooked_refresh<0>),
                                    reinterpret_cast<void*>(&hooked_refresh<1>)};
  bool any = false;
  for (std::size_t kind = 0; kind < kPanelKinds; ++kind) {
    void* refresh = natives.refreshes[kind];
    if (refresh &&
        MH_CreateHook(refresh, hooks[kind], reinterpret_cast<void**>(&original_refreshes[kind])) ==
            MH_OK &&
        MH_EnableHook(refresh) == MH_OK) {
      any = true;
    }
  }
  return any;
}

bool install(const Natives& given, Logger log) {
  natives = given;
  log_line = log;
  if (!natives.set_array || !natives.call_screen || !natives.string_assign) {
    return false;
  }
  if (!hook_refresh() && log_line) {
    log_line(
        "HUD character stats: the panel's refresh was not found; a change shows when the "
        "inventory opens again");
  }
  return MH_CreateHook(natives.set_array, reinterpret_cast<void*>(&hooked_set_array),
                       reinterpret_cast<void**>(&original_set_array)) == MH_OK &&
         MH_EnableHook(natives.set_array) == MH_OK &&
         MH_CreateHook(natives.call_screen, reinterpret_cast<void*>(&hooked_call_screen),
                       reinterpret_cast<void**>(&original_call_screen)) == MH_OK &&
         MH_EnableHook(natives.call_screen) == MH_OK;
}

namespace {

// { hide, set } as rows; not active for anything but a map (null: the game's own).
StatRows stat_rows_of(const sdk::Value* rows) {
  StatRows next;
  if (!rows || rows->tag() != sdk::Tag::Map) {
    return next;
  }
  next.active = true;
  const sdk::Value* hide = kcd2s::integration::script_field(*rows, "hide");
  if (hide && hide->tag() == sdk::Tag::Array) {
    for (const sdk::Value& name : hide->as_array()) {
      if (name.tag() == sdk::Tag::Str && next.hidden.size() < kMostStats) {
        next.hidden.push_back(name.as_str());
      }
    }
  }
  next.shown = rows_of(kcd2s::integration::script_field(*rows, "set"));
  return next;
}

}  // namespace

bool handle_runtime_message(const sdk::Value& message) {
  if (kcd2s::integration::script_operation(message) != "hudCharacterStats") {
    return false;
  }
  StatSettings next;
  const sdk::Value* rows = kcd2s::integration::script_field(message, "rows");
  next.panel = stat_rows_of(rows);
  // The Player screen's list: its own rows when `list` is given (null: the game's own list),
  // else the panel's.
  const sdk::Value* list =
      next.panel.active ? kcd2s::integration::script_field(*rows, "list") : nullptr;
  if (list) {
    next.list_own = true;
    next.list = stat_rows_of(list);
  }
  std::lock_guard<std::mutex> lock(rows_mutex);
  wanted = std::move(next);
  refresh_wanted.store(true);
  return true;
}

void tick(bool menu_open) {
  const std::int64_t due = refresh_at.load();
  const bool change_due = due != 0 && now_ms() >= due;
  // Probe: a change that came while no panel can be filled again, and why (logged a few times).
  static int unfilled_logged = 0;
  if (change_due && (!menu_open || !open_panel) && log_line && unfilled_logged < 5) {
    ++unfilled_logged;
    log_line("HUD character stats PROBE a change not shown: menu open %d, panel %p", int(menu_open),
             open_panel);
  }
  // A closed screen's panel is not touched again: the next open refreshes it anyway. Forgotten only
  // once a screen that was open closed: the flag of an open screen comes some frames after the
  // game filled the panel, and forgetting it then lost every panel just opened.
  static bool was_open = false;
  if (!menu_open) {
    if (was_open) {
      open_panel = nullptr;
    }
    was_open = false;
    refresh_wanted.store(false);
    refresh_at.store(0);
    return;
  }
  was_open = true;
  if (change_due) {
    refresh_at.store(0);
    refresh_wanted.store(true);
  }
  const Refresh refresh = open_panel ? original_refreshes[open_kind] : nullptr;
  if (!refresh || !refresh_wanted.exchange(false)) {
    return;
  }
  // Still the panel the game refreshed (its class's vtable), so the call is the game's own.
  if (*static_cast<const void* const*>(open_panel) != open_vtable) {
    open_panel = nullptr;
    return;
  }
  refresh(open_panel);
  if (log_line) {
    log_line("HUD character stats: the open panel filled again");
  }
}

void refresh_after_change() {
  refresh_at.store(now_ms() + kRefreshAfterChangeMs);
}

}  // namespace kcds::runtime::hud::character_stats
