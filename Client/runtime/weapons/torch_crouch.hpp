// The torch while the local player crouches. KCD2 takes the torch out of the left hand as the
// body goes into its crouch, without its holster animation, and gives it back on standing up; its
// light stays meanwhile, so a crouched player lit the place with no torch in the hand.
//
// The game does it with its hands' usage: the actor's item holders tell the actor's hand helper
// (actor + 0xa58) which hands an animation needs free (0 both free, 1 the left, 2 the right, 3
// both, HandsUsageChanged in weapons_install.cpp). The helper takes the items out of the hands it
// is told (no holster), keeps them in a list per hand and gives them back once the hand is free
// again; its torch light (TorchLightUpdate) burns while the left hand or that list holds a torch.
//
// Both are hooked (weapon_set.cpp), for the local player only:
// - a usage that would take the torch out of the left hand leaves that hand alone while the body
//   crouches, so the torch stays in the hand with its light. The torch key and an interaction (a
//   pressed key of the player's that neither moves the body nor crouches) let the game take it as
//   it does standing, and the torch stays away until the left hand holds a torch again;
// - the torch light goes out whenever the left hand holds no torch, so no light burns from a torch
//   taken out of the hand;
// - the torch key (or a resource's draw) with no torch in the hand while crouched draws it: the
//   game's draw only keeps the torch for the stance there (it shows on standing up), so the left
//   hand is given back, kept free while the torch comes, and the draw's animation run as standing.
//
// Plain code, no game calls: what the hooks saw in, whether the game may take the torch out.
#pragma once

#include <cstring>

namespace kcds::runtime::weapons {

// How long after a key press the hand's change is that key's doing, seconds.
inline constexpr double kTorchKeySeconds = 0.6;
// How long after the crouch key the body counts as crouching: the game takes the torch in the
// frame of the press, the stance shows a frame or two later.
inline constexpr double kCrouchKeySeconds = 0.6;
// How long after an interaction's key the game may take the torch for it (a pick-up's walk to the
// item, a chest's open animation).
inline constexpr double kInteractionSeconds = 3.0;
// How long a torch drawn while crouched may take to reach the hand, its left hand kept free.
inline constexpr double kCrouchedDrawSeconds = 2.0;

// A usage the game asked for that takes the left hand: whether it is of the local player's
// left-hand torch, the stance read last frame (crouched), and how long ago the keys were pressed
// (negative: never).
struct TorchHolster {
  bool local_torch = false;
  bool crouched = false;
  double since_crouch_key = -1.0;
  double since_torch_key = -1.0;
  double since_interaction = -1.0;
};

inline bool recent(double since, double window) {
  return since >= 0.0 && since <= window;
}

// Whether the torch stays in the hand: the crouch would take it, and nothing else asked for it.
inline bool keep_torch_in_hand(const TorchHolster& holster) {
  if (!holster.local_torch) {
    return false;
  }
  if (recent(holster.since_torch_key, kTorchKeySeconds) ||
      recent(holster.since_interaction, kInteractionSeconds)) {
    return false;
  }
  return holster.crouched || recent(holster.since_crouch_key, kCrouchKeySeconds);
}

// Whether the player's action, pressed, is the crouch key.
// (toggle_crouch, with movedown from the same key in the same frame; crouch and xi_crouch on other
// key maps.)
inline bool is_crouch_action(const char* name) {
  static const char* const kCrouch[] = {"toggle_crouch", "movedown", "crouch", "xi_crouch"};
  if (!name) {
    return false;
  }
  for (const char* crouch : kCrouch) {
    if (std::strcmp(name, crouch) == 0) {
      return true;
    }
  }
  return false;
}

// Whether the player's action, pressed, is the torch key.
inline bool is_torch_action(const char* name) {
  return name &&
         (std::strcmp(name, "toggle_torch") == 0 || std::strcmp(name, "xi_toggle_torch") == 0);
}

// Whether the player's action, pressed, is an interaction: any key that neither moves the body or
// the camera, nor crouches, nor is the torch key.
inline bool is_interaction_action(const char* name) {
  if (!name || !*name || is_crouch_action(name) || is_torch_action(name)) {
    return false;
  }
  static const char* const kMoving[] = {
      "moveforward", "moveback", "moveleft",     "moveright",      "rotateyaw", "rotatepitch",
      "xi_movey",    "xi_movex", "xi_rotateyaw", "xi_rotatepitch", "sprint",    "xi_sprint",
      "jump",        "xi_jump",  "walk",         "toggle_walk",
  };
  for (const char* moving : kMoving) {
    if (std::strcmp(name, moving) == 0) {
      return false;
    }
  }
  return true;
}

// The hands' usage (0 both hands free, 1 the left, 2 the right, 3 both): whether it takes the left
// hand, and the same usage with the left hand left alone.
inline bool takes_left_hand(int usage) {
  return usage == 1 || usage == 3;
}

inline int left_hand_left_alone(int usage) {
  return usage == 1 ? 0 : usage == 3 ? 2 : usage;
}

// Whether the torch key, pressed with no torch in the hand, must give the left hand back first:
// the crouch the game asked for holds it, and the game draws no torch into a held hand.
inline bool free_left_hand_to_draw(bool crouched, bool torch_in_hand, int asked_usage) {
  return crouched && !torch_in_hand && takes_left_hand(asked_usage);
}

}  // namespace kcds::runtime::weapons
