#include "body_carry_tick.hpp"

#include "../action_hints/resource_action_hints.hpp"
#include "../appearance/components.hpp"
#include "../attach/player_attach.hpp"
#include "../core/client_internal.hpp"
#include "../core/log.hpp"
#include "../core/natives.hpp"
#include "../crafting/station_clips.hpp"
#include "../ground/ground_items.hpp"
#include "../knockout/knockout.hpp"
#include "../pickpocket/pickpocket_tick.hpp"
#include "../replicas/remote.hpp"
#include "body_carry.hpp"
#include "carried_slave.hpp"
#include "carried_slave_hook.hpp"
#include "carry_items.hpp"

#include <cmath>
#include <unordered_map>
#include <vector>

namespace kcds::game_client {

namespace {

// A carried player's body keeps a clip of the carry on its layer 0. The carrier's carry plays
// the body's clips through its slave scope; on another player's screen the carrier is a replica
// whose clips the replication plays from its owner's, and its slave scope's clip could end there
// with nothing after it (with a woman carrying: the body went without a clip for seconds, a stiff
// plank on a third player's screen). Once the body has gone without one for a while
// (restart_slave_clip), the carried body's looped idle (1d-corpse_idle_turns_s, else
// corpse_idle_s) is started on it; the carry's next clip replaces it as usual.
void keep_slave_clip(std::uint32_t carrier, const kcds::runtime::carry::CorpseCarryState& carry,
                     void* body, bool player_body, double now,
                     std::unordered_map<std::uint32_t, double>& empty_since) {
  void* skeleton = body ? kcds::runtime::crafting::clips::skeleton_of(body) : nullptr;
  if (!skeleton) {
    empty_since.erase(carrier);
    return;
  }
  using Count = unsigned(__fastcall*)(void* skeleton, unsigned layer);
  constexpr std::size_t kClipCount = 15;
  if (slot<Count>(skeleton, kClipCount)(skeleton, 0) != 0) {
    empty_since.erase(carrier);
    return;
  }
  const double since = empty_since.try_emplace(carrier, now).first->second;
  if (!kcds::runtime::carry::restart_slave_clip(carry.state, now - since, player_body)) {
    return;
  }
  void* character = kcds::runtime::crafting::clips::character_of(body);
  int clip = kcds::runtime::crafting::clips::clip_id(character, "1d-corpse_idle_turns_s");
  if (clip < 0) {
    clip = kcds::runtime::crafting::clips::clip_id(character, "corpse_idle_s");
  }
  constexpr float kBlend = 0.3f;
  const bool started =
      clip >= 0 && kcds::runtime::crafting::clips::start(
                       skeleton, clip, kcds::runtime::crafting::clips::kLoopFlag, kBlend, 0.0f);
  log("CARRY corpse carry of player=%u: body entity=%u had no carry clip for %.2f s, idle "
      "restarted (clip %d, started=%u)",
      carrier, carry.entity, now - since, clip, unsigned(started));
  empty_since.erase(carrier);
}

// Every corpse carry in this game (the local player's and every replica's) that carries a
// player's body keeps a clip on it (keep_slave_clip).
void keep_corpse_carries(void* entity_system, void* local_actor, std::uint32_t local_entity_id,
                         std::uint32_t local_player) {
  // Since when a carried player's body has had no clip on its layer 0, by carrier.
  static std::unordered_map<std::uint32_t, double> empty_since;
  const double now = local::clock_seconds();
  auto player_body = [&](std::uint32_t entity) {
    if (entity && entity == local_entity_id) {
      return true;
    }
    for (const auto& [id, remote] : remotes) {
      if (remote.engine_id == entity) {
        return true;
      }
    }
    return false;
  };
  auto keep = [&](std::uint32_t carrier, void* actor) {
    kcds::runtime::carry::CorpseCarryState carry;
    if (!kcds::runtime::carry::corpse_carry_state(actor, carry) || carry.state == 0 ||
        !carry.entity) {
      empty_since.erase(carrier);
      return;
    }
    void* body = entity_system ? get_entity(entity_system, carry.entity) : nullptr;
    keep_slave_clip(carrier, carry, body, player_body(carry.entity), now, empty_since);
  };
  if (local_actor && local_player) {
    keep(local_player, local_actor);
  }
  for (const auto& [id, remote] : remotes) {
    if (remote.actor) {
      keep(std::uint32_t(id), remote.actor);
    }
  }
}

// The actor's actions (actor + 640): vtable + 64 finds a running action by type, with a reference
// the caller releases (the action's vtable + 16). An action's vtable + 112 is its type and
// vtable + 280 asks it to finish (the corpse carry's release's call on the body's carried action,
// when that has not ended).
constexpr std::size_t kActorActions = 640;
constexpr std::size_t kActionsFind = 64 / 8;
constexpr std::size_t kReleaseReference = 16 / 8;
constexpr std::size_t kActionType = 112 / 8;
constexpr std::size_t kFinishAction = 280 / 8;
constexpr std::uint8_t kCarriedAction = 36;

// The local player's own body after a carry of it ended: the game ends the body's carried action
// on the release, unless the carry finds it ended. Once the body has not been held for a while
// (end_stale_carried) and still runs it, that action is asked to finish as the release would. A
// man carried by another player's replica, put down and woken once carried a body afterwards
// with his plain idle instead of the carry's (the body at his hips); this was not reproduced.
void end_stale_carried_action(void* local_actor, bool held, double now) {
  static double released_at = 0;
  static double next_check = 0;
  if (held || !local_actor) {
    released_at = now;
    return;
  }
  if (now < next_check) {
    return;
  }
  next_check = now + 0.5;
  void* actions =
      *reinterpret_cast<void**>(static_cast<std::uint8_t*>(local_actor) + kActorActions);
  if (!actions) {
    return;
  }
  void* action = nullptr;
  using FindAction = void(__fastcall*)(void* actions, void** action, std::uint8_t type);
  slot<FindAction>(actions, kActionsFind)(actions, &action, kCarriedAction);
  if (!action) {
    return;
  }
  using ActionType = std::uint8_t(__fastcall*)(void* action);
  if (kcds::runtime::carry::end_stale_carried(held, now - released_at, true) &&
      slot<ActionType>(action, kActionType)(action) == kCarriedAction) {
    using FinishAction = void(__fastcall*)(void* action, std::uint64_t, std::uint64_t);
    slot<FinishAction>(action, kFinishAction)(action, 0, 0);
    log("CARRY local player's body still had the carried action %.1f s after its carry; ended",
        now - released_at);
  }
  using Reference = void(__fastcall*)(void* object);
  slot<Reference>(action, kReleaseReference)(action);
}

}  // namespace

// Players' bodies carried on the shoulder: the server's carries on this game's
// bodies, and the local player's own pick-ups and let-gos to the server.
void tick_body_carry(void* entity_system, void* local_actor, void* local_entity) {
  std::vector<kcd2s::integration::BodyCarry> carries;
  {
    std::lock_guard<std::mutex> lock(network_mutex);
    carries = client->peer().take_body_carries();
  }
  const std::uint32_t local_entity_id =
      local_entity
          ? *reinterpret_cast<std::uint32_t*>(static_cast<std::uint8_t*>(local_entity) + 12)
          : 0;
  kcds::runtime::carry::Players players;
  players.local = std::uint32_t(local_network_id.load());
  players.local_actor = local_actor;
  players.body_of = [&](std::uint32_t player) {
    kcds::runtime::carry::Body body;
    if (player == players.local) {
      body.actor = local_actor;
      body.entity = local_entity_id;
    } else if (auto it = remotes.find(player); it != remotes.end()) {
      body.actor = it->second.actor;
      body.entity = it->second.engine_id;
    }
    return body;
  };
  players.player_of = [&](std::uint32_t entity) -> std::uint32_t {
    for (const auto& [id, remote] : remotes) {
      if (remote.engine_id == entity) {
        return std::uint32_t(id);
      }
    }
    return 0;
  };
  // The game's own "Grab" (BasicAIActions: @ui_hud_grab on the grab_body action, our key
  // attack_special, which calls RequestGrabCorpse) over a knocked-out player's replica within
  // reach, which the game does not offer on a player replica by itself (no AI actions).
  constexpr std::int64_t kGrabHint = -51;
  // The body's root (its hips) lies about 1.9 m from a player standing at its feet.
  constexpr float kGrabReach = 2.2f;
  static bool grab_offered = false;
  std::uint32_t nearest_entity = 0;
  kcds::runtime::pickpocket::Body local_body;
  // The game offers its grab only to men (BasicAIActions: not IsFemale). A player woman plays the
  // player's male clips (appearance/female_skeleton.hpp, turned to her skeleton by
  // animation/female_retarget.hpp), the carry's among them, so the client offers it to her as
  // well, on a player's body only. The gender is read again once a second, for the carried body's
  // animation.
  static bool local_female = false;
  static double next_gender_read = 0;
  const double now_seconds = local::clock_seconds();
  if (local_actor && now_seconds >= next_gender_read) {
    next_gender_read = now_seconds + 1;
    local_female = kcds::runtime::appearance::components::worn(local_actor).gender == "female";
  }
  // The players' bodies, for the carry's slave animation (carry/carried_slave.hpp).
  begin_player_bodies();
  note_player_body(local_entity_id, players.local, local_female);
  for (const auto& [id, remote] : remotes) {
    note_player_body(remote.engine_id, std::uint32_t(id), remote.female);
  }
  // A passenger behind a horse's saddle has to get down first.
  if (local_actor && !kcds::runtime::attach::local_passenger() &&
      kcds::runtime::carry::carried_entity(local_actor) == 0 && body_of(local_entity, local_body)) {
    float best = kGrabReach;
    for (const auto& [id, remote] : remotes) {
      kcds::runtime::pickpocket::Body body;
      // A fainted player is not knocked out: the server refuses its carry.
      if (!kcds::runtime::knockout::replica_down(std::uint32_t(id)) ||
          kcds::runtime::knockout::replica_fainted(std::uint32_t(id)) ||
          kcds::runtime::carry::body_held(std::uint32_t(id), remote.engine_id, local_actor) ||
          !body_of(get_entity(entity_system, remote.engine_id), body)) {
        continue;
      }
      const float dx = body.position[0] - local_body.position[0];
      const float dy = body.position[1] - local_body.position[1];
      const float distance = std::sqrt(dx * dx + dy * dy);
      if (distance <= best && std::fabs(body.position[2] - local_body.position[2]) < 1.5f) {
        best = distance;
        nearest_entity = remote.engine_id;
      }
    }
  }
  if (nearest_entity) {
    kcds::runtime::action_hints::EngineHint hint;
    hint.id = kGrabHint;
    hint.key = "attack_special";
    hint.text = "@ui_hud_grab";
    hint.localized = true;
    hint.on_fire = [local_actor, nearest_entity] {
      kcds::runtime::carry::pick_up(local_actor, nearest_entity);
    };
    kcds::runtime::action_hints::set_engine_hint(hint);
    grab_offered = true;
  } else if (grab_offered) {
    kcds::runtime::action_hints::clear_engine_hint(kGrabHint);
    grab_offered = false;
  }
  for (const auto& report : kcds::runtime::carry::tick(carries, players)) {
    log("CARRY local player %s the body of player=%u",
        report.kind == kcd2s::integration::BodyCarryReport::Kind::Started ? "picked up"
                                                                          : "let go of",
        report.carried);
    std::lock_guard<std::mutex> lock(network_mutex);
    client->peer().send_body_carry_report(report);
  }
  end_stale_carried_action(local_actor,
                           local_entity_id && kcds::runtime::carry::body_held(
                                                  players.local, local_entity_id, local_actor),
                           now_seconds);
  keep_corpse_carries(entity_system, local_actor, local_entity_id, players.local);
}

// Where an item lying in the world is (its entity's position), for a carry's put-down.
bool carried_item_position(void* item, float* position) {
  void* framework = framework_slot ? *framework_slot : nullptr;
  auto actors =
      framework ? *reinterpret_cast<void**>(static_cast<std::uint8_t*>(framework) + 1304) : nullptr;
  void* entities =
      actors ? *reinterpret_cast<void**>(static_cast<std::uint8_t*>(actors) + 48) : nullptr;
  const std::uint32_t id = kcds::runtime::ground::entity_of(item);
  void* entity = entities && id ? get_entity(entities, id) : nullptr;
  const float* tm = entity ? slot<const float*(__fastcall*)(void*)>(entity, 32)(entity) : nullptr;
  if (!tm) {
    return false;
  }
  position[0] = tm[3];
  position[1] = tm[7];
  position[2] = tm[11];
  return true;
}

// Tells the server where the local player's carry let its item go (CARRY_REPORT).
void report_carry_put_down(const std::array<std::uint8_t, 16>& item_class, const float* position) {
  kcd2s::integration::CarryPutDown put_down;
  put_down.item = item_class;
  std::memcpy(put_down.position, position, sizeof(put_down.position));
  std::lock_guard<std::mutex> lock(network_mutex);
  client->peer().send_carry_put_down(put_down);
}

}  // namespace kcds::game_client
