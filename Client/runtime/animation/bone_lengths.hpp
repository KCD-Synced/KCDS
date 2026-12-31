// The lengths of a body's bones, as a layer of Player.setModelShape changes them
// (appearance/shape/worn_shape.hpp): a pose modifier on the pose the body is drawn with (stage 2,
// pushed by the character's animation pass, upper_body::add_pass_listener) moves the joints apart
// (bone_stretch.hpp). It comes after the woman's retarget, which sets her bones, and before what
// reaches for a place in the world (pointing, held hands). Only what is drawn changes: the body's
// speed, its collision and what a blow hits stay the game's.
//
// Engine thread, except the modifier, which runs in the game's animation jobs.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace kcds::runtime::animation::bone_lengths {

// Joints by name, each with the share of its bone's length that is added.
using Lengths = std::vector<std::pair<std::string, float>>;

// Listens to the characters' animation pass.
void install();

// Every frame for a player's body (its engine entity) whose bones have other lengths.
void keep(void* entity, const Lengths& lengths);

// The body has its own lengths again, or is gone.
void forget(void* entity);

// The world went away.
void reset();

}  // namespace kcds::runtime::animation::bone_lengths
