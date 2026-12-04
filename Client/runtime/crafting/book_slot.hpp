// An alchemy table's things stay put where its model has no place for them.
//
// The alchemy minigame puts each of the table's things at its place on the table's model: a
// helper named by the thing's slot_name (the recipe book's "dummy_alchemy_book"), every frame
// (WHGame 1.5.5). The game's helper lookup finds the helper of a model that has none at the
// model's origin, so on a table whose model has no such helper (the plain alchemyTable prefab's
// alchemy_table_b, a stove without the dummies the level's tables have) the recipe book was put
// inside the stove and could not be seen. The placing is hooked: a thing it puts exactly on the
// table's origin goes back to where it was, its own item slot.
//
// Engine thread.
#pragma once

namespace kcds::runtime::crafting::book_slot {

using Logger = void (*)(const char* format, ...);

// `place_at_slot`: the minigame's placing of a thing at its helper (its signature in
// crafting_install.cpp). False when it is missing or could not be hooked.
bool install(void* place_at_slot, Logger logger);

}  // namespace kcds::runtime::crafting::book_slot
