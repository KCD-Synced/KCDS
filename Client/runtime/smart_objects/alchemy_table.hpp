// The alchemy table a script places, made the working one a level has (alchemy_table_parts.hpp).
//
// Engine thread.
#pragma once

#include <vector>

namespace kcds::runtime::smart_objects::alchemy_table {

// Completes the entities a prefab was just built of when its table is the older prefab's; any other
// prefab stays as it is. True when it was one.
bool complete(const std::vector<void*>& entities);

}  // namespace kcds::runtime::smart_objects::alchemy_table
