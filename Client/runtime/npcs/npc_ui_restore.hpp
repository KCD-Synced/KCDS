// Visibility restoration and skeleton safety guards for server NPCs across native game screens.
//
// When a native game screen such as the inventory, vendor or map opens, the game hides nearby NPC
// entities and may drop or reset their character skeletons. Showing a hidden body again or closing
// a screen that covered the world can reset its skeleton layers to the bind pose, so cached script
// animations, facial expressions and replica clip sequences must be cleared silently and re-applied
// once the body is visible with a live skeleton and no screen covers the world.
#pragma once

#include <string_view>

namespace kcds::runtime::npcs {

// How long a body stays hidden with no game screen open before it is shown again. This leaves the
// game's own hiding right before a screen counts as open alone, while recovering a body left
// hidden without a screen.
inline constexpr double kHiddenGraceSeconds = 2.0;

// How long a level NPC that was hidden during a screen stays hidden after the screen closes before
// the client attempts a bounded recovery unhide.
inline constexpr double kLevelNpcHiddenGraceSeconds = 2.0;

// Retry interval when unhiding a body left hidden by a screen fails on the first tick.
inline constexpr double kScreenUnhideRetrySeconds = 0.05;

// Upper bounds on automatic unhide retries so stubbornly hidden bodies never spam Hide(false).
inline constexpr unsigned kMaxScreenUnhideAttempts = 8;
inline constexpr unsigned kMaxLevelNpcUnhideAttempts = 3;

// Delay after showing a hidden body again before a looping animation is re-applied once more, in
// case the engine resets the animation controller on the frame after the entity becomes visible.
inline constexpr double kRestoreReapplyDelaySeconds = 0.25;

// Per-NPC visibility state tracked across ticks to detect screen-close restoration and hidden-to-
// visible transitions.
struct UiRestoreState {
  // When the body was first seen hidden with no game screen open; negative while not waiting.
  double hidden_since = -1.0;
  // When a looping animation should be silently re-applied after unhiding; negative when idle.
  double reapply_at = -1.0;
  // Earliest time to retry a failed screen-close unhide; negative when ready immediately.
  double unhide_retry_at = -1.0;
  // Consecutive failed unhide attempts after a screen closed.
  unsigned unhide_attempts = 0;
  // Consecutive failed fallback unhide attempts for a level NPC stuck hidden after a screen.
  unsigned level_unhide_attempts = 0;
  // Whether the body was hidden on the previous tick.
  bool was_hidden = false;
  // Whether the body was observed hidden while a game screen was open.
  bool hidden_during_screen = false;
  // Whether a full-screen native menu covered the world on the previous tick.
  bool was_world_covered = false;
  // Latched when world_covered clears while screen_open is still true or the body is still hidden,
  // so screen_closed is never lost across staggered frame transitions.
  bool pending_screen_close = false;
  // Metadata for the most recent unhide action so note_unhide_result can restore state on failure.
  bool last_unhide_from_screen = false;
  bool last_unhide_had_screen_close = false;
  bool last_unhide_level_npc = false;
};

// Action to take for an NPC body's visibility on the current tick.
struct BodyVisibilityAction {
  // True while the body should be treated as hidden on this tick.
  bool body_hidden = false;
  // True when the caller should show the hidden entity now.
  bool unhide = false;
  // True when the body transitioned from hidden to visible on this tick (unhidden by the client or
  // by the game), so all cached animation state should be silently cleared and re-applied.
  bool restored_visible = false;
  // True when a world-covering screen closed on this tick, so looping animations, expressions and
  // replica clip sequences should be silently cleared and re-applied without restarting one-shots
  // that were never hidden. Dialogue choices that only hold the pointer do not trigger this.
  bool screen_closed = false;
  // True once after an unhide settle window so a looping animation dropped by a delayed engine
  // reset after showing the entity is silently re-applied.
  bool reapply_loop = false;
};

// Returns true when an encoded NPC animation field ("<seq>|<loop>|...") requests a looping clip
// or looping fragment.
inline bool is_looping_animation_field(std::string_view field) {
  const std::size_t first = field.find('|');
  if (first == std::string_view::npos) {
    return false;
  }
  const std::size_t second = field.find('|', first + 1);
  if (second == std::string_view::npos) {
    return field.substr(first + 1) == "1";
  }
  return field.substr(first + 1, second - first - 1) == "1";
}

// Decides whether a hidden NPC body should stay hidden, be shown again, or have its animation state
// silently reset after becoming visible or after a world-covering screen closes. `screen_open`
// includes pointer-holding overlays such as dialogue choices so hiding grace timers stay paused;
// `world_covered` is true only for full screens that actually cover the world and drive animation
// reset/gating. Level NPCs wait out a grace period after a screen closes before a bounded recovery
// unhide, and are never forced visible when hidden without a screen.
inline BodyVisibilityAction evaluate_body_visibility(UiRestoreState& state, bool has_entity,
                                                     bool entity_hidden, bool screen_open,
                                                     bool world_covered, bool level_npc,
                                                     double now) {
  BodyVisibilityAction action;
  const bool screen_just_closed = state.was_world_covered && !world_covered;
  state.was_world_covered = world_covered;

  if (!has_entity) {
    state.hidden_since = -1.0;
    state.reapply_at = -1.0;
    state.unhide_retry_at = -1.0;
    action.body_hidden = true;
    return action;
  }

  if (world_covered) {
    state.reapply_at = -1.0;
    state.pending_screen_close = false;
    state.unhide_retry_at = -1.0;
    state.unhide_attempts = 0;
    state.level_unhide_attempts = 0;
  } else if (screen_just_closed) {
    state.pending_screen_close = true;
  }

  const bool effective_screen_closed = screen_just_closed || state.pending_screen_close;

  if (!entity_hidden) {
    action.restored_visible = state.was_hidden;
    action.screen_closed = effective_screen_closed;
    if (action.restored_visible) {
      state.reapply_at = world_covered ? -1.0 : now + kRestoreReapplyDelaySeconds;
    } else if (!world_covered && state.reapply_at >= 0.0 && now >= state.reapply_at) {
      action.reapply_loop = true;
      state.reapply_at = -1.0;
    }
    state.was_hidden = false;
    state.hidden_during_screen = false;
    state.hidden_since = -1.0;
    state.pending_screen_close = false;
    state.unhide_retry_at = -1.0;
    state.unhide_attempts = 0;
    state.level_unhide_attempts = 0;
    state.last_unhide_from_screen = false;
    state.last_unhide_had_screen_close = false;
    state.last_unhide_level_npc = false;
    action.body_hidden = false;
    return action;
  }

  state.was_hidden = true;
  if (screen_open) {
    state.hidden_during_screen = true;
    state.hidden_since = -1.0;
    state.reapply_at = -1.0;
    action.body_hidden = true;
    return action;
  }

  if (level_npc) {
    if (!state.hidden_during_screen || state.level_unhide_attempts >= kMaxLevelNpcUnhideAttempts) {
      state.hidden_since = -1.0;
      state.reapply_at = -1.0;
      action.body_hidden = true;
      return action;
    }
    if (state.hidden_since < 0.0) {
      state.hidden_since = now;
      state.reapply_at = -1.0;
      action.body_hidden = true;
      return action;
    }
    if (now - state.hidden_since < kLevelNpcHiddenGraceSeconds) {
      action.body_hidden = true;
      return action;
    }
    state.was_hidden = false;
    state.hidden_during_screen = false;
    state.hidden_since = -1.0;
    state.pending_screen_close = false;
    state.reapply_at = now + kRestoreReapplyDelaySeconds;
    state.last_unhide_from_screen = true;
    state.last_unhide_had_screen_close = effective_screen_closed;
    state.last_unhide_level_npc = true;
    action.unhide = true;
    action.restored_visible = true;
    action.screen_closed = effective_screen_closed;
    action.body_hidden = false;
    return action;
  }

  if (state.hidden_during_screen) {
    if (state.unhide_retry_at >= 0.0 && now < state.unhide_retry_at) {
      action.body_hidden = true;
      return action;
    }
    state.was_hidden = false;
    state.hidden_during_screen = false;
    state.hidden_since = -1.0;
    state.pending_screen_close = false;
    state.unhide_retry_at = -1.0;
    state.reapply_at = now + kRestoreReapplyDelaySeconds;
    state.last_unhide_from_screen = true;
    state.last_unhide_had_screen_close = effective_screen_closed;
    state.last_unhide_level_npc = false;
    action.unhide = true;
    action.restored_visible = true;
    action.screen_closed = effective_screen_closed;
    action.body_hidden = false;
    return action;
  }

  if (state.hidden_since < 0.0) {
    state.hidden_since = now;
    state.reapply_at = -1.0;
    action.body_hidden = true;
    return action;
  }

  if (now - state.hidden_since < kHiddenGraceSeconds) {
    action.body_hidden = true;
    return action;
  }

  state.was_hidden = false;
  state.hidden_since = -1.0;
  state.pending_screen_close = false;
  state.reapply_at = now + kRestoreReapplyDelaySeconds;
  state.last_unhide_from_screen = false;
  state.last_unhide_had_screen_close = effective_screen_closed;
  state.last_unhide_level_npc = false;
  action.unhide = true;
  action.restored_visible = true;
  action.screen_closed = effective_screen_closed;
  action.body_hidden = false;
  return action;
}

// Records whether the caller's Hide(false) actually revealed the entity. On failure, screen-close
// state and latched screen transitions are preserved with bounded retry backoff.
inline void note_unhide_result(UiRestoreState& state, BodyVisibilityAction& action, double now,
                               bool succeeded) {
  if (succeeded) {
    state.unhide_retry_at = -1.0;
    state.unhide_attempts = 0;
    state.level_unhide_attempts = 0;
    state.last_unhide_from_screen = false;
    state.last_unhide_had_screen_close = false;
    state.last_unhide_level_npc = false;
    return;
  }
  state.was_hidden = true;
  state.reapply_at = -1.0;
  if (state.last_unhide_level_npc) {
    state.hidden_during_screen = true;
    state.pending_screen_close = state.pending_screen_close || state.last_unhide_had_screen_close;
    state.hidden_since = now;
    ++state.level_unhide_attempts;
  } else if (state.last_unhide_from_screen) {
    state.hidden_during_screen = true;
    state.pending_screen_close = state.pending_screen_close || state.last_unhide_had_screen_close;
    ++state.unhide_attempts;
    state.unhide_retry_at =
        now + (state.unhide_attempts < kMaxScreenUnhideAttempts ? kScreenUnhideRetrySeconds
                                                                : kHiddenGraceSeconds);
  }
  action.body_hidden = true;
  action.restored_visible = false;
  action.screen_closed = false;
}

// Whether a simulated NPC body is ready to queue or watch a script animation or facial expression.
// Only full world-covering screens pause animation driving; dialogue choices keep NPCs animating.
inline bool can_drive_npc_animation(bool has_entity, bool body_hidden, bool has_skeleton,
                                    bool world_covered = false) {
  return has_entity && !body_hidden && has_skeleton && !world_covered;
}

// Whether a replica NPC body is safe to touch during replica transform, prop, weapon and animation
// replay work. Skipping while a full-screen menu covers the world, the entity is hidden, or the
// character lacks a live skeleton avoids touching invalidated skeleton instances.
inline bool can_update_replica_transform(bool has_entity, bool body_hidden, bool world_covered,
                                         bool has_skeleton) {
  return has_entity && !body_hidden && !world_covered && has_skeleton;
}

// Active animation watch fields on a simulated NPC body.
struct AnimationWatchState {
  bool fragment_watched = false;
  bool clip_watched = false;
  double clip_started = 0.0;
  int clip_id = -1;
};

// Disarms active clip and fragment watches without reporting an animation end to the server.
// Returns true when an active fragment watch was cleared.
inline bool disarm_animation_watches_silently(AnimationWatchState& watches) {
  const bool had_fragment = watches.fragment_watched;
  watches.fragment_watched = false;
  watches.clip_watched = false;
  watches.clip_started = 0.0;
  watches.clip_id = -1;
  return had_fragment;
}

}  // namespace kcds::runtime::npcs
