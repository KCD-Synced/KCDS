// The stage 2 modifier for Player.setModelShape (appearance/shape/worn_shape.hpp) changes the
// lengths of bones and carries worn weapons out with the clothes. The character's animation pass
// pushes it after the woman's retarget and before pointing and held hands. Only the drawn pose
// changes. The body's speed, collision and what a blow hits stay the game's.
//
// Engine thread, except the modifier, which runs in the game's animation jobs.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kcds::runtime::appearance::shape {
struct WeaponPart;
}

namespace kcds::runtime::animation::bone_lengths {

// Joints by name, each with the share of its bone's length that is added.
using Lengths = std::vector<std::pair<std::string, float>>;

// Shared by the body and its inventory figure. Each character has its own joints.
struct Changes {
  Lengths lengths;
  std::shared_ptr<const std::vector<appearance::shape::WeaponPart>> weapons;
  std::vector<float> weights;

  bool operator==(const Changes&) const = default;
};

// Listens to the characters' animation pass.
void install();

// Every frame while the layers change the drawn pose of a player's body (its engine entity).
void keep(void* entity, const std::shared_ptr<const Changes>& changes);

// The body has its own pose again, or is gone.
void forget(void* entity);

// The world went away.
void reset();

}  // namespace kcds::runtime::animation::bone_lengths
