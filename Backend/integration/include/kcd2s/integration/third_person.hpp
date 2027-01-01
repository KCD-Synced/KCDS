#pragma once
#include <cstdint>
#include <vector>

// The third-person camera of the local player (KCDS addition ThirdPerson and
// Player.setThirdPersonLimits).
//
//   THIRD_PERSON : server -> a player's client, on the control channel (0):
//                  [tag][u8 mode][u8 wheel][u16 farthest, centimetres, low byte first]
//                  [u8 free movement].
//                  mode 0 = allowed (the F5 key toggles between the views), 1 = disabled (first
//                  person only), 2 = forced (third person only). wheel 0 = the mouse wheel leaves
//                  the camera alone, 1 = it moves the third person nearer and farther, 2 = it also
//                  goes between the first and the third person. farthest = how far behind the
//                  player the player may put the camera. free movement 0 = the player always moves
//                  as the game has it, 1 = they may move freely under the camera out of combat,
//                  2 = in combat too. Sent when any of them changes for the
//                  player and, while they are not the defaults, to a player whose world got ready;
//                  a client goes back to the defaults whenever it leaves a world.
namespace kcd2s::integration {

inline constexpr std::uint8_t kThirdPersonTag = 58;

inline constexpr std::uint8_t kThirdPersonAllowed = 0;
inline constexpr std::uint8_t kThirdPersonDisabled = 1;
inline constexpr std::uint8_t kThirdPersonForced = 2;

inline constexpr std::uint8_t kThirdPersonWheelOff = 0;
inline constexpr std::uint8_t kThirdPersonWheelDistance = 1;
inline constexpr std::uint8_t kThirdPersonWheelFull = 2;

inline constexpr std::uint8_t kFreeMovementOff = 0;
inline constexpr std::uint8_t kFreeMovementPeace = 1;
inline constexpr std::uint8_t kFreeMovementAlways = 2;

struct ThirdPersonRules {
  std::uint8_t mode = kThirdPersonAllowed;
  std::uint8_t wheel = kThirdPersonWheelFull;
  std::uint16_t farthest_cm = 400;
  std::uint8_t free_movement = kFreeMovementPeace;
};

// A distance a server may set: 1 to 12 m.
inline constexpr std::uint16_t kThirdPersonLeastCm = 100;
inline constexpr std::uint16_t kThirdPersonMostCm = 1200;

inline bool valid_third_person(const ThirdPersonRules& rules) {
  return rules.mode <= kThirdPersonForced && rules.wheel <= kThirdPersonWheelFull &&
         rules.farthest_cm >= kThirdPersonLeastCm && rules.farthest_cm <= kThirdPersonMostCm &&
         rules.free_movement <= kFreeMovementAlways;
}

inline std::vector<std::uint8_t> encode_third_person(const ThirdPersonRules& rules) {
  return {kThirdPersonTag,
          rules.mode,
          rules.wheel,
          std::uint8_t(rules.farthest_cm & 0xff),
          std::uint8_t(rules.farthest_cm >> 8),
          rules.free_movement};
}

inline bool decode_third_person(const std::vector<std::uint8_t>& p, ThirdPersonRules& rules) {
  if (p.size() != 6 || p[0] != kThirdPersonTag) {
    return false;
  }
  const ThirdPersonRules read{p[1], p[2], std::uint16_t(p[3] | (p[4] << 8)), p[5]};
  if (!valid_third_person(read)) {
    return false;
  }
  rules = read;
  return true;
}

}  // namespace kcd2s::integration
