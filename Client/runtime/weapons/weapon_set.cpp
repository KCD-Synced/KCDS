#include "weapon_set.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <typeinfo>
#include <vector>

#include "../body_state/body_readings.hpp"
#include "../core/game_layouts.hpp"
#include "../input/cuffs.hpp"
#include "../input/frozen.hpp"
#include "../input/resource_input.hpp"
#include "drawn_weapons.hpp"
#include "torch_crouch.hpp"
#include "kcd2s/integration/script_channel.hpp"

#include "MinHook.h"

namespace kcds::runtime::weapons::set {
namespace {

namespace sdk = kcd2s::sdk;

constexpr std::size_t kActorSoul = kcds::layouts::Actor::kSoul;
constexpr std::size_t kActorPlayerInput = 2952;
constexpr std::size_t kPlayerInputActor = 16;
// The soul's items, their quick access and its weapon manager (virtual getters).
constexpr std::size_t kSoulItems = 480 / 8;
constexpr std::size_t kItemsQuickAccess = 392 / 8;
constexpr std::size_t kQuickAccessWeapons = 128 / 8;
// The weapon manager.
constexpr std::size_t kSelect = 40 / 8;
constexpr std::size_t kSlotUsable = 272 / 8;
constexpr std::size_t kRunSelected = 72 / 8;
constexpr std::size_t kSelectedSlot = 96 / 8;
constexpr std::size_t kSlotAllowed = 120 / 8;
constexpr std::size_t kSlots = 48;
constexpr std::size_t kSlotSize = 48;
constexpr std::size_t kSlotSecondary = 8;
constexpr unsigned kSlotCount = 4;
// The game's finish reason of an action that ran to its end.
constexpr std::uint8_t kFinishedNormally = 0;
// How long a torch toggle may take to show in the left hand, and a weapon action to end, seconds.
constexpr double kTorchSeconds = 3.0;
constexpr double kActionSeconds = 10.0;
constexpr std::size_t kMaxQueued = 64;
// The draw key: its action, how long a press may last to be a tap (the key's holdTriggerDelay
// in the game's defaultProfile.xml) and how long after the release the game may act first.
constexpr char kDrawKeyAction[] = "toggle_holster_qam_weapon";
constexpr double kTapSeconds = 0.25;
constexpr double kKeyWaitSeconds = 0.35;

using Getter = void*(__fastcall*)(void* object);
using SelectedSlot = std::uint32_t(__fastcall*)(void* manager);
using SlotAllowed = bool(__fastcall*)(void* manager, std::uint32_t slot);
using Select = void*(__fastcall*)(void* manager, unsigned slot, char on);
using TorchToggle = void(__fastcall*)(void* input);
using TorchDraw = void(__fastcall*)(void* actor, std::uint8_t flag);
TorchToggle original_torch_toggle = nullptr;
using IsTorch = bool(__fastcall*)(void* item);

template <class T>
T at(const void* object, std::size_t offset) {
  T value{};
  std::memcpy(&value, static_cast<const std::uint8_t*>(object) + offset, sizeof(value));
  return value;
}

template <class Function>
Function slot(void* object, std::size_t index) {
  return (*static_cast<Function**>(object))[index];
}

double seconds_now() {
  using clock = std::chrono::steady_clock;
  return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

// The finish callback handed to the manager: an MSVC std::function<void(FinishReason)> whose
// callable (a ticket) lives in the function's own storage. The game moves and destroys it as
// its own; the call reports the reason for the ticket.
struct FinishCallable {
  const void* const* table;
  std::uint32_t ticket;
};

struct GameFunction {
  alignas(8) std::uint8_t storage[56];
  void* impl;
};
static_assert(sizeof(GameFunction) == 64, "an MSVC std::function is 64 bytes");

void finished(std::uint32_t ticket, std::uint8_t reason);

void* __fastcall callable_copy(FinishCallable* self, void* where) {
  auto* copy = static_cast<FinishCallable*>(where);
  copy->table = self->table;
  copy->ticket = self->ticket;
  return copy;
}

void __fastcall callable_call(FinishCallable* self, std::uint8_t* reason) {
  finished(self->ticket, reason ? *reason : kFinishedNormally);
}

const std::type_info* __fastcall callable_type(FinishCallable*) {
  return &typeid(FinishCallable);
}

void __fastcall callable_delete(FinishCallable*, bool) {
}

const void* __fastcall callable_get(FinishCallable* self) {
  return &self->ticket;
}

// _Copy, _Move, _Do_call, _Target_type, _Delete_this, _Get.
const void* const kCallableTable[] = {
    reinterpret_cast<const void*>(&callable_copy),   reinterpret_cast<const void*>(&callable_copy),
    reinterpret_cast<const void*>(&callable_call),   reinterpret_cast<const void*>(&callable_type),
    reinterpret_cast<const void*>(&callable_delete), reinterpret_cast<const void*>(&callable_get),
};

using RunSelected = bool(__fastcall*)(void* manager, GameFunction* done);
using RunSlot = void*(__fastcall*)(void* slot, std::uint8_t* result, void* actor, char animated,
                                   int selected, void* done);
RunSlot original_run_slot = nullptr;
// Set while this client's own call runs, so the hook keeps the game's result code of that call.
bool capturing = false;
int captured_code = -1;

void* __fastcall hooked_run_slot(void* slot_entry, std::uint8_t* result, void* actor, char animated,
                                 int selected, void* done) {
  void* answer = original_run_slot(slot_entry, result, actor, animated, selected, done);
  if (capturing && result) {
    captured_code = result[0];
  }
  return answer;
}

struct Request {
  std::int64_t id;
  sdk::Value body;
};

struct Reply {
  std::int64_t id;
  sdk::Value value;
};

struct Event {
  std::string action;
  bool ok;
  std::string reason;
};

Natives natives;
std::mutex queue_mutex;
std::vector<Request> requests;
std::vector<Reply> replies;
std::vector<Event> events;

// The local player's actor, as the last frame had it (engine thread).
void* own_actor = nullptr;
// Set while this client's own Weapons call toggles the torch: a resource asked for it.
bool own_torch_toggle = false;
bool torch_refusal_logged = false;

bool torch_draw_refused() {
  return input::cuffs::cuffed() || input::frozen::frozen() ||
         input::action_disabled("toggle_torch") || input::action_disabled("xi_toggle_torch");
}

// The running action (engine thread): its name ('draw', 'holster', 'torchDraw',
// 'torchHolster'), its ticket and when it started; none when action is empty.
std::string action;
std::uint32_t ticket = 0;
// The draw key (engine thread): when it went down and whether the set was drawn then, and when a
// tap of it is carried out unless the game acted (negative: none).
double key_down_at = -1;
bool key_drawn_before = false;
double key_check_at = -1;
double started_at = 0.0;
bool torch_wanted = false;
// The torch while crouched (torch_crouch.hpp): the local player as the last frame saw them,
// their stance then, and when the crouch key, the torch key and an interaction's key were last
// pressed (negative: never). The game's hooks may run on another thread than the frame's.
std::atomic<void*> torch_actor{nullptr};
std::atomic<bool> torch_actor_crouched{false};
std::atomic<double> crouch_key_at{-1.0};
std::atomic<double> torch_key_at{-1.0};
std::atomic<double> interaction_at{-1.0};
// The torch took out of the left hand by an interaction while crouched: it stays away until the
// left hand holds a torch again (torch_crouch.hpp).
std::atomic<bool> torch_taken_by_interaction{false};
// The local player's hands' usage as the game last asked for it, and its flag (-1: not yet).
std::atomic<int> asked_usage{-1};
// When the torch was last drawn while crouched (negative: never): the crouch's usage
// leaves the left hand alone while the torch is on its way into it.
std::atomic<double> crouched_draw_at{-1.0};
std::atomic<unsigned> asked_flag{0};
// The actor's hand helper (C_HumanHandHelper) and, in it, its torch light.
constexpr std::size_t kActorHandHelper = 0xa58;
constexpr std::size_t kHandHelperLight = 0x68;
// The helper's answer to its hands' usage (0 both free, 1 the left, 2 the right, 3 both): (helper,
// usage, flag); its torch light's update and putting the light out.
using HandsUsage = void(__fastcall*)(void* helper, int usage, std::uint8_t flag);
using TorchLightUpdate = void(__fastcall*)(void* helper);
using TorchLightOff = void(__fastcall*)(void* light);
HandsUsage original_hands_usage = nullptr;
TorchLightUpdate original_light_update = nullptr;

void raise(const std::string& name, bool ok, const char* reason) {
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (events.size() < kMaxQueued) {
    events.push_back(Event{name, ok, reason});
  }
}

void finished(std::uint32_t done, std::uint8_t reason) {
  if (action.empty() || done != ticket) {
    return;
  }
  const bool ok = reason == kFinishedNormally;
  raise(action, ok, ok ? "" : "interrupted");
  if (natives.log && !ok) {
    natives.log("WEAPONS %s ended with reason %u", action.c_str(), unsigned(reason));
  }
  action.clear();
}

void* weapon_manager(void* actor) {
  void* soul = actor ? at<void*>(actor, kActorSoul) : nullptr;
  void* items = soul ? slot<Getter>(soul, kSoulItems)(soul) : nullptr;
  void* quick_access = items ? slot<Getter>(items, kItemsQuickAccess)(items) : nullptr;
  return quick_access ? slot<Getter>(quick_access, kQuickAccessWeapons)(quick_access) : nullptr;
}

void* slot_item(void* manager, std::uint32_t index, bool secondary) {
  return at<void*>(manager, kSlots + kSlotSize * index + (secondary ? kSlotSecondary : 0));
}

bool in_hand(void* actor, void* item) {
  return item && (item_in_hand(actor, false) == item || item_in_hand(actor, true) == item);
}

struct State {
  void* manager = nullptr;
  std::uint32_t slot = 0;
  bool has_weapon = false;
  bool drawn = false;
  bool allowed = false;
  bool torch = false;
};

State state_of(void* actor) {
  State state;
  state.manager = weapon_manager(actor);
  if (state.manager) {
    const std::uint32_t selected = slot<SelectedSlot>(state.manager, kSelectedSlot)(state.manager);
    state.slot = selected < kSlotCount ? selected : 0;
    void* primary = slot_item(state.manager, state.slot, false);
    void* secondary = slot_item(state.manager, state.slot, true);
    state.has_weapon = primary || secondary;
    state.drawn = in_hand(actor, primary) || in_hand(actor, secondary);
    state.allowed = slot<SlotAllowed>(state.manager, kSlotAllowed)(state.manager, state.slot);
  }
  void* left = item_in_hand(actor, true);
  state.torch = left && natives.is_torch && reinterpret_cast<IsTorch>(natives.is_torch)(left);
  return state;
}

sdk::Value state_value(void* actor) {
  const State state = state_of(actor);
  return sdk::Value(sdk::Value::Map{
      {"available", sdk::Value(state.manager != nullptr)},
      {"slot", sdk::Value(std::int64_t(state.slot))},
      {"hasWeapon", sdk::Value(state.has_weapon)},
      {"drawn", sdk::Value(state.drawn)},
      {"allowed", sdk::Value(state.allowed)},
      {"torch", sdk::Value(state.torch)},
      {"busy", sdk::Value(!action.empty())},
  });
}

// Why the local player cannot act now, or null.
const char* locked() {
  if (input::cuffs::cuffed() || input::frozen::frozen()) {
    return "locked";
  }
  if (!action.empty()) {
    return "busy";
  }
  return nullptr;
}

// Draws ('draw'), holsters ('holster') or toggles ('toggle') the selected set: null once the
// game's action started, else why not.
const char* run_weapon(void* actor, const std::string& wanted) {
  if (const char* reason = locked()) {
    return reason;
  }
  const State state = state_of(actor);
  if (!state.manager) {
    return "unavailable";
  }
  if (!state.has_weapon) {
    return "noWeapon";
  }
  if (wanted == "draw" && state.drawn) {
    return "alreadyDrawn";
  }
  if (wanted == "holster" && !state.drawn) {
    return "notDrawn";
  }
  if (!state.allowed) {
    return "notAllowed";
  }
  GameFunction done{};
  auto* callable = reinterpret_cast<FinishCallable*>(done.storage);
  callable->table = kCallableTable;
  callable->ticket = ++ticket;
  done.impl = callable;
  action = state.drawn ? "holster" : "draw";
  started_at = seconds_now();
  capturing = true;
  captured_code = -1;
  const bool started = slot<RunSelected>(state.manager, kRunSelected)(state.manager, &done);
  capturing = false;
  if (!started) {
    if (natives.log) {
      natives.log("WEAPONS %s refused by the game (result %d)", action.c_str(), captured_code);
    }
    // The animated holster finds no animation for a player's body here (its item handling's
    // prepare answers none, result 2), for the game's own key alike: the weapon goes back where
    // it hangs as human:HolsterWeapon puts it, at once, still equipped and in its set.
    if (state.drawn && weapons::holster(actor)) {
      raise(action, true, "");
      action.clear();
      return nullptr;
    }
    action.clear();
    return "refused";
  }
  return nullptr;
}

// Selects weapon set `wanted` (0 to 3) as the game's quick access does, without drawing it: null
// once selected, else why not.
const char* select_set(void* actor, std::int64_t wanted) {
  if (const char* reason = locked()) {
    return reason;
  }
  void* manager = weapon_manager(actor);
  if (!manager) {
    return "unavailable";
  }
  if (wanted < 0 || wanted >= std::int64_t(kSlotCount)) {
    return "invalid";
  }
  const auto index = unsigned(wanted);
  // The outfit has no such set (belts and sheaths add them).
  if (!slot<SlotAllowed>(manager, kSlotUsable)(manager, index)) {
    return "notAllowed";
  }
  if (slot<SelectedSlot>(manager, kSelectedSlot)(manager) != index) {
    slot<Select>(manager, kSelect)(manager, index, 1);
  }
  return nullptr;
}

const char* run_torch(void* actor, const std::string& wanted) {
  if (const char* reason = locked()) {
    return reason;
  }
  void* input = at<void*>(actor, kActorPlayerInput);
  if (!natives.torch_toggle || !natives.is_torch || !input ||
      at<void*>(input, kPlayerInputActor) != actor) {
    return "unavailable";
  }
  const bool drawn = state_of(actor).torch;
  if (wanted == "draw" && drawn) {
    return "alreadyDrawn";
  }
  if (wanted == "holster" && !drawn) {
    return "notDrawn";
  }
  // A resource's toggle is the torch key's: the torch goes away while crouched too.
  own_torch_toggle = true;
  torch_key_at = seconds_now();
  reinterpret_cast<TorchToggle>(natives.torch_toggle)(input);
  own_torch_toggle = false;
  action = drawn ? "torchHolster" : "torchDraw";
  torch_wanted = !drawn;
  ++ticket;
  started_at = seconds_now();
  return nullptr;
}

sdk::Value answer(const sdk::Value& request, void* actor) {
  const std::string op = kcd2s::integration::script_operation(request);
  if (!actor) {
    return op == "weaponsState" ? sdk::Value() : sdk::Value(std::string("notInWorld"));
  }
  if (op == "weaponsState") {
    return state_value(actor);
  }
  if (op == "weaponsSelect") {
    const sdk::Value* index = kcd2s::integration::script_field(request, "slot");
    std::int64_t wanted = -1;
    if (index && index->tag() == sdk::Tag::Int) {
      wanted = index->as_int();
    } else if (index && index->tag() == sdk::Tag::Double) {
      wanted = std::int64_t(index->as_double());
    }
    const char* reason = select_set(actor, wanted);
    if (natives.log) {
      natives.log("WEAPONS select %lld: %s", static_cast<long long>(wanted),
                  reason ? reason : "selected");
    }
    return sdk::Value(std::string(reason ? reason : "started"));
  }
  const sdk::Value* how = kcd2s::integration::script_field(request, "how");
  const std::string wanted = how && how->tag() == sdk::Tag::Str ? how->as_str() : "";
  if (wanted != "draw" && wanted != "holster" && wanted != "toggle") {
    return sdk::Value(std::string("invalid"));
  }
  const char* reason = nullptr;
  if (op == "weaponsSet") {
    reason = run_weapon(actor, wanted);
  } else if (op == "weaponsTorch") {
    reason = run_torch(actor, wanted);
  } else {
    return sdk::Value();
  }
  if (natives.log) {
    natives.log("WEAPONS %s %s: %s", op.c_str(), wanted.c_str(), reason ? reason : "started");
  }
  return sdk::Value(std::string(reason ? reason : "started"));
}

// A torch toggle shows in the left hand; a weapon action that never reports its end (the game
// dropped it) is let go.
void watch(void* actor) {
  if (action.empty()) {
    return;
  }
  const bool torch = action == "torchDraw" || action == "torchHolster";
  const double waited = seconds_now() - started_at;
  if (torch) {
    if (actor && state_of(actor).torch == torch_wanted) {
      raise(action, true, "");
      action.clear();
    } else if (waited > kTorchSeconds) {
      raise(action, false, "refused");
      action.clear();
    }
    return;
  }
  if (waited > kActionSeconds) {
    raise(action, false, "interrupted");
    action.clear();
  }
}

double since(const std::atomic<double>& at_time, double now) {
  const double then = at_time.load();
  return then < 0 ? -1.0 : now - then;
}

// The local player's torch in the left hand, or null (any other actor, no torch, no test of one).
void* local_left_torch(void* helper) {
  void* actor = torch_actor.load();
  if (!actor || !helper || !natives.is_torch || at<void*>(actor, kActorHandHelper) != helper) {
    return nullptr;
  }
  void* left = item_in_hand(actor, true);
  return left && reinterpret_cast<IsTorch>(natives.is_torch)(left) ? left : nullptr;
}

// The hands' usage: while the local player crouches the torch stays in the left hand, unless the
// torch key or an interaction asked for it (torch_crouch.hpp). Every other actor's, and every
// usage that leaves the left hand, runs as the game asked.
void __fastcall hooked_hands_usage(void* helper, int usage, std::uint8_t flag) {
  void* actor = torch_actor.load();
  const bool own = actor && helper && at<void*>(actor, kActorHandHelper) == helper;
  if (!own) {
    original_hands_usage(helper, usage, flag);
    return;
  }
  asked_usage = usage;
  asked_flag = flag;
  const bool torch = local_left_torch(helper) != nullptr;
  if (torch) {
    torch_taken_by_interaction = false;
    crouched_draw_at = -1.0;
  }
  if (!torch && takes_left_hand(usage) && torch_actor_crouched.load() &&
      recent(since(crouched_draw_at, seconds_now()), kCrouchedDrawSeconds)) {
    if (natives.log) {
      natives.log("TORCH hands usage %d while the torch is drawn crouched: left hand left free",
                  usage);
    }
    original_hands_usage(helper, left_hand_left_alone(usage), flag);
    return;
  }
  if (!torch || !takes_left_hand(usage)) {
    original_hands_usage(helper, usage, flag);
    return;
  }
  const double now = seconds_now();
  TorchHolster holster;
  holster.local_torch = !torch_taken_by_interaction.load();
  holster.crouched = torch_actor_crouched.load();
  holster.since_crouch_key = since(crouch_key_at, now);
  holster.since_torch_key = since(torch_key_at, now);
  holster.since_interaction = since(interaction_at, now);
  const bool keep = keep_torch_in_hand(holster);
  if (!keep && holster.crouched && recent(holster.since_interaction, kInteractionSeconds)) {
    torch_taken_by_interaction = true;
  }
  if (natives.log) {
    natives.log(
        "TORCH hands usage %d: crouched=%u crouch key %.2f s, torch key %.2f s, interaction "
        "%.2f s ago: %s",
        usage, unsigned(holster.crouched), holster.since_crouch_key, holster.since_torch_key,
        holster.since_interaction, keep ? "kept in the hand" : "taken out");
  }
  original_hands_usage(helper, keep ? left_hand_left_alone(usage) : usage, flag);
}

// The torch light: the game keeps it burning for a torch it took out of the hand for a while; the
// local player's goes out whenever their left hand holds no torch.
void __fastcall hooked_light_update(void* helper) {
  original_light_update(helper);
  void* actor = torch_actor.load();
  if (!natives.torch_light_off || !actor || !helper ||
      at<void*>(actor, kActorHandHelper) != helper || local_left_torch(helper)) {
    return;
  }
  reinterpret_cast<TorchLightOff>(natives.torch_light_off)(static_cast<std::uint8_t*>(helper) +
                                                           kHandHelperLight);
}

// A tap of the draw key the game did not act on by now: the selected set drawn or holstered as
// Weapons.toggle does.
void carry_out_key_tap(void* actor) {
  if (key_check_at < 0 || seconds_now() < key_check_at) {
    return;
  }
  key_check_at = -1;
  if (!actor || !action.empty()) {
    return;
  }
  const State state = state_of(actor);
  if (!state.has_weapon || state.drawn != key_drawn_before) {
    return;
  }
  const char* reason = run_weapon(actor, "toggle");
  if (natives.log) {
    natives.log("WEAPONS draw key tap: %s", reason ? reason : "started");
  }
}

// The torch key with no torch in the hand while crouched: the crouch holds the left hand, so the
// game would not draw; the left hand is given back first (torch_crouch.hpp), and the crouch's next
// usage keeps the drawn torch in it.
void free_left_hand_to_draw(void* actor) {
  if (!actor || !original_hands_usage || actor != torch_actor.load()) {
    return;
  }
  void* helper = at<void*>(actor, kActorHandHelper);
  const int usage = asked_usage.load();
  if (!helper || !weapons::free_left_hand_to_draw(torch_actor_crouched.load(),
                                                  local_left_torch(helper) != nullptr, usage)) {
    return;
  }
  if (natives.log) {
    natives.log("TORCH crouched: torch key with no torch, left hand given back (usage %d -> %d)",
                usage, left_hand_left_alone(usage));
  }
  original_hands_usage(helper, left_hand_left_alone(usage),
                       static_cast<std::uint8_t>(asked_flag.load()));
}

}  // namespace

// The torch's draw while crouched (torch_crouch.hpp). The game's draw (TorchDraw) starts the draw
// animation only past its gate, which a crouch closes; then it only keeps the torch for the stance,
// given to the hand on standing up. Here the gate's branch runs as standing: the draw's state event
// (0x76, hand 3) on the actor's animation state, the torch taken up by the inventory, the state
// event's end.
void draw_torch_crouched(void* actor) {
  auto* draw = static_cast<std::uint8_t*>(natives.torch_draw);
  const auto call_target = [draw](std::size_t at_call) {
    std::int32_t rel = 0;
    std::memcpy(&rel, draw + at_call + 1, 4);
    return draw + at_call + 5 + rel;
  };
  using StateEvent = std::uint8_t(__fastcall*)(void* state, std::uint8_t hand);
  using StateEnd = void(__fastcall*)(void* state);
  using Getter = void*(__fastcall*)(void* self);
  using TakeUp = std::uint8_t(__fastcall*)(void* self, std::uint8_t draw);
  void* state = at<void*>(actor, 0x9d0);
  void* owner = at<void*>(actor, 0x668);
  if (draw[0x62] != 0xe8 || draw[0x152] != 0xe8 || !state || !owner) {
    if (natives.log) {
      natives.log("TORCH crouched: the draw's animation is unavailable, drawn as the game does");
    }
    reinterpret_cast<TorchDraw>(natives.torch_draw)(actor, 1);
    return;
  }
  const bool started = reinterpret_cast<StateEvent>(call_target(0x62))(state, 3) != 0;
  bool taken = false;
  if (started) {
    void* inventory = (*reinterpret_cast<Getter**>(owner))[0x1e0 / 8](owner);
    void* items =
        inventory ? (*reinterpret_cast<Getter**>(inventory))[0x188 / 8](inventory) : nullptr;
    taken = items && (*reinterpret_cast<TakeUp**>(items))[0xa8 / 8](items, 1) != 0;
  }
  reinterpret_cast<StateEnd>(call_target(0x152))(state);
  if (natives.log) {
    natives.log("TORCH crouched: torch key with no torch, draw animation %s, torch %s",
                started ? "started" : "refused", taken ? "taken up" : "not taken up");
  }
}

// The torch toggle (the torch key's and a resource's): refuse a draw by the local player while
// cuffed, frozen or blocked by a resource, and allow drawing while crouched when no torch is held
// (torch_crouch.hpp). Every other toggle runs as the game's.
void __fastcall hooked_torch_toggle(void* input) {
  void* actor = input ? at<void*>(input, kPlayerInputActor) : nullptr;
  const bool own = actor && actor == own_actor;
  if (own && !own_torch_toggle && !torch_drawn(actor) && torch_draw_refused()) {
    if (natives.log && !torch_refusal_logged) {
      natives.log(
          "WEAPONS torch draw refused: the player is cuffed, frozen or the torch is blocked");
      torch_refusal_logged = true;
    }
    return;
  }
  torch_refusal_logged = false;
  void* helper = actor ? at<void*>(actor, kActorHandHelper) : nullptr;
  if (!natives.torch_draw || !actor || actor != torch_actor.load() || !helper ||
      !torch_actor_crouched.load() || local_left_torch(helper)) {
    original_torch_toggle(input);
    return;
  }
  free_left_hand_to_draw(actor);
  crouched_draw_at = seconds_now();
  draw_torch_crouched(actor);
}

bool drawn(void* actor) {
  return actor && state_of(actor).drawn;
}

bool torch_drawn(void* actor) {
  return actor && state_of(actor).torch;
}

int selected_slot(void* actor) {
  const State state = actor ? state_of(actor) : State{};
  return state.manager ? int(state.slot) : -1;
}

bool select_slot(void* actor, unsigned index) {
  void* manager = actor ? weapon_manager(actor) : nullptr;
  if (!manager || index >= kSlotCount) {
    return false;
  }
  if (slot<SelectedSlot>(manager, kSelectedSlot)(manager) == index) {
    return true;
  }
  slot<Select>(manager, kSelect)(manager, index, 1);
  return true;
}

void on_action(void* local_actor, const char* name, unsigned mode) {
  if (name && mode == 1) {
    const double now = seconds_now();
    if (is_crouch_action(name)) {
      crouch_key_at = now;
    } else if (is_torch_action(name)) {
      torch_key_at = now;
    } else if (is_interaction_action(name)) {
      interaction_at = now;
      // Which keys the player pressed with a torch in the hand while crouched: what counts as an
      // interaction here.
      if (natives.log && local_actor && torch_actor_crouched.load() &&
          state_of(local_actor).torch) {
        natives.log("TORCH crouched: action %s pressed, counts as an interaction", name);
      }
    }
  }
  if (!name || std::strcmp(name, kDrawKeyAction) != 0) {
    return;
  }
  const double now = seconds_now();
  if (mode == 1) {
    key_down_at = now;
    key_drawn_before = local_actor && state_of(local_actor).drawn;
    return;
  }
  if (mode == 2 && key_down_at >= 0) {
    if (now - key_down_at <= kTapSeconds) {
      key_check_at = now + kKeyWaitSeconds;
    }
    key_down_at = -1;
  }
}

void install(const Natives& given) {
  natives = given;
  const bool hooked = natives.run_slot &&
                      MH_CreateHook(natives.run_slot, reinterpret_cast<void*>(&hooked_run_slot),
                                    reinterpret_cast<void**>(&original_run_slot)) == MH_OK &&
                      MH_EnableHook(natives.run_slot) == MH_OK;
  if (natives.log && !hooked) {
    natives.log("WEAPONS the game's reasons for a refused set action are unavailable");
  }
  const bool usage_hooked =
      natives.hands_usage &&
      MH_CreateHook(natives.hands_usage, reinterpret_cast<void*>(&hooked_hands_usage),
                    reinterpret_cast<void**>(&original_hands_usage)) == MH_OK &&
      MH_EnableHook(natives.hands_usage) == MH_OK;
  const bool light_hooked =
      natives.torch_light_update && natives.torch_light_off &&
      MH_CreateHook(natives.torch_light_update, reinterpret_cast<void*>(&hooked_light_update),
                    reinterpret_cast<void**>(&original_light_update)) == MH_OK &&
      MH_EnableHook(natives.torch_light_update) == MH_OK;
  const bool toggle_hooked =
      natives.torch_toggle &&
      MH_CreateHook(natives.torch_toggle, reinterpret_cast<void*>(&hooked_torch_toggle),
                    reinterpret_cast<void**>(&original_torch_toggle)) == MH_OK &&
      MH_EnableHook(natives.torch_toggle) == MH_OK;
  if (natives.log && natives.torch_toggle && !toggle_hooked) {
    natives.log("WEAPONS the torch key cannot be held off (its hook failed)");
  }
  if (natives.log) {
    natives.log(
        "WEAPONS torch kept in the hand while crouched: %s; torch light only with the "
        "torch: %s; torch drawn while crouched: %s",
        usage_hooked ? "installed" : "unavailable", light_hooked ? "installed" : "unavailable",
        toggle_hooked && natives.torch_draw ? "installed" : "unavailable");
  }
  if (natives.log) {
    natives.log("WEAPONS set actions installed; torch %s",
                natives.torch_toggle && natives.is_torch ? "available" : "unavailable");
  }
}

bool handle_runtime_message(const sdk::Value& message) {
  if (kcd2s::integration::script_operation(message) != "syncRequest") {
    return false;
  }
  const sdk::Value* id = kcd2s::integration::script_field(message, "id");
  const sdk::Value* request = kcd2s::integration::script_field(message, "request");
  if (!id || id->tag() != sdk::Tag::Int || !request ||
      kcd2s::integration::script_operation(*request).rfind("weapons", 0) != 0) {
    return false;
  }
  std::lock_guard<std::mutex> lock(queue_mutex);
  if (requests.size() < kMaxQueued) {
    requests.push_back(Request{id->as_int(), *request});
  }
  return true;
}

void frame(void* local_actor) {
  own_actor = local_actor;
  std::vector<Request> taken;
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    taken.swap(requests);
  }
  std::vector<Reply> answered;
  for (const Request& request : taken) {
    answered.push_back(Reply{request.id, answer(request.body, local_actor)});
  }
  if (!local_actor && !action.empty()) {
    raise(action, false, "interrupted");
    action.clear();
  }
  watch(local_actor);
  carry_out_key_tap(local_actor);
  torch_actor = local_actor;
  torch_actor_crouched =
      local_actor && kcds::runtime::body_state::read_tags(local_actor, false).crouched;
  std::lock_guard<std::mutex> lock(queue_mutex);
  for (Reply& reply : answered) {
    replies.push_back(std::move(reply));
  }
}

void pump(const RuntimeSender& send) {
  std::vector<Reply> taken_replies;
  std::vector<Event> taken_events;
  {
    std::lock_guard<std::mutex> lock(queue_mutex);
    taken_replies.swap(replies);
    taken_events.swap(events);
  }
  for (const Reply& reply : taken_replies) {
    send(sdk::Value(sdk::Value::Map{{"op", sdk::Value(std::string("syncReply"))},
                                    {"id", sdk::Value(reply.id)},
                                    {"value", reply.value}}));
  }
  for (const Event& event : taken_events) {
    send(sdk::Value(sdk::Value::Map{{"op", sdk::Value(std::string("weaponsEvent"))},
                                    {"action", sdk::Value(event.action)},
                                    {"ok", sdk::Value(event.ok)},
                                    {"reason", sdk::Value(event.reason)}}));
  }
}

}  // namespace kcds::runtime::weapons::set
