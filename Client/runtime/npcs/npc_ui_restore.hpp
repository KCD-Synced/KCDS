// Visibility restoration and skeleton safety guards for server NPCs across native game screens.
//
// When a native game screen such as the inventory or map opens, the game hides nearby NPC entities
// and may drop or reset their character skeletons. Showing a hidden body again resets its skeleton
// layers to the bind pose, so cached script animations, facial expressions and replica clip
// sequences must be cleared silently and re-applied once the body is visible with a live skeleton.
#pragma once

namespace kcds::runtime::npcs {

// How long a body stays hidden with no game screen open before it is shown again. This leaves the
// game's own hiding right before a screen counts as open alone, while recovering a body left
// hidden without a screen.
inline constexpr double kHiddenGraceSeconds = 2.0;

// Per-NPC visibility state tracked across ticks to detect screen-close restoration and hidden-to-
// visible transitions.
struct UiRestoreState {
  // When the body was first seen hidden with no game screen open; negative while not waiting.
  double hidden_since = -1.0;
  // Whether the body was hidden on the previous tick.
  bool was_hidden = false;
  // Whether the body was observed hidden while a game screen was open.
  bool hidden_during_screen = false;
};

// Action to take for an NPC body's visibility on the current tick.
struct BodyVisibilityAction {
  // True while the body should be treated as hidden on this tick.
  bool body_hidden = false;
  // True when the caller should show the hidden entity now.
  bool unhide = false;
  // True when the body transitioned from hidden to visible on this tick (unhidden by the client or
  // by the game), so animation state should be silently cleared and re-applied.
  bool restored_visible = false;
};

// Decides whether a hidden NPC body should stay hidden, be shown again, or have its animation state
// silently reset after becoming visible. Level NPCs are left to the game to unhide, but their
// hidden-to-visible transition still triggers an animation state reset.
inline BodyVisibilityAction evaluate_body_visibility(UiRestoreState& state, bool has_entity,
                                                     bool entity_hidden, bool screen_open,
                                                     bool level_npc, double now) {
  BodyVisibilityAction action;
  if (!has_entity) {
    state.hidden_since = -1.0;
    action.body_hidden = true;
    return action;
  }

  if (!entity_hidden) {
    action.restored_visible = state.was_hidden;
    state.was_hidden = false;
    state.hidden_during_screen = false;
    state.hidden_since = -1.0;
    action.body_hidden = false;
    return action;
  }

  state.was_hidden = true;
  if (screen_open) {
    state.hidden_during_screen = true;
    state.hidden_since = -1.0;
    action.body_hidden = true;
    return action;
  }

  if (level_npc) {
    state.hidden_since = -1.0;
    action.body_hidden = true;
    return action;
  }

  if (state.hidden_during_screen) {
    state.was_hidden = false;
    state.hidden_during_screen = false;
    state.hidden_since = -1.0;
    action.unhide = true;
    action.restored_visible = true;
    action.body_hidden = false;
    return action;
  }

  if (state.hidden_since < 0.0) {
    state.hidden_since = now;
    action.body_hidden = true;
    return action;
  }

  if (now - state.hidden_since < kHiddenGraceSeconds) {
    action.body_hidden = true;
    return action;
  }

  state.was_hidden = false;
  state.hidden_since = -1.0;
  action.unhide = true;
  action.restored_visible = true;
  action.body_hidden = false;
  return action;
}

// Whether a simulated NPC body is ready to queue or watch a script animation or facial expression.
inline bool can_drive_npc_animation(bool has_entity, bool body_hidden, bool has_skeleton) {
  return has_entity && !body_hidden && has_skeleton;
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
