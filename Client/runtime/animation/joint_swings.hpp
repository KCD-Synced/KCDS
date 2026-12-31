// How the joints of one body swing, as a layer of Player.setModelShape changes it
// (appearance/shape/worn_shape.hpp). The game lets some joints swing by itself: an attachment of
// the body named like the joint holds a pendulum, its own on every body. Its values are changed in
// place and given back when no layer wants others.
//
// Engine thread.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "swing.hpp"

namespace kcds::runtime::animation::joint_swings {

// Joints by name, each with a wish for it; a joint can have several.
using Swings = std::vector<std::pair<std::string, SwingShare>>;

// Every frame for a body (its engine entity) with wishes, and once without them to give it back
// what it had. A joint the game does not let swing on this body stays as it is.
void keep(void* entity, const Swings& swings);

// Whether joints of the body still swing as `keep` had them.
bool changed(void* entity);

// The body went away.
void forget(void* entity);

// The world went away, and its bodies with it.
void reset();

}  // namespace kcds::runtime::animation::joint_swings
