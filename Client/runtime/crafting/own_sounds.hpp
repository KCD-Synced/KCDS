// The sounds the game keeps for its one player, WHGame 1.5.5: the clip of a dice throw
// (minigame_dice_shake) starts dice_shake_player, dice_bowl_put_player and dice_wood1_player, which
// have no range (distance_culling 65535 in Libs/GameAudio/special.xml). In a multiplayer world that
// clip also plays on other bodies, and their throws were heard across the whole map. Each has an
// ordinary twin with a range of 5 m: every body but the local player's plays that one.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace kcds::runtime::crafting::sounds {

struct OwnSound {
  const char* own;       // as the local player hears their own
  const char* ordinary;  // the same sound with a range
};

inline constexpr std::array<OwnSound, 3> kOwnSounds{{
    {"dice_shake_player", "dice_shake"},
    {"dice_bowl_put_player", "dice_bowl_put"},
    {"dice_wood1_player", "dice_wood1"},
}};

// The audio system's ids of one of them; 0 while it has none.
struct OwnSoundIds {
  std::uint32_t own = 0;
  std::uint32_t ordinary = 0;
};

// The trigger a body plays for the one its clip asks for.
inline std::uint32_t trigger_for_body(const std::array<OwnSoundIds, kOwnSounds.size()>& ids,
                                      std::uint32_t trigger, bool local_body) {
  if (local_body || trigger == 0) {
    return trigger;
  }
  for (const OwnSoundIds& one : ids) {
    if (one.own == trigger && one.ordinary != 0) {
      return one.ordinary;
    }
  }
  return trigger;
}

}  // namespace kcds::runtime::crafting::sounds
