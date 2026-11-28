// Merging a mod's patches of an object-tree table (Libs/Tables/Character/CharacterComponent.xml)
// into the table itself.
//
// The game reads a patch of an object-tree table as more trees: each top node of the patch becomes
// a root of its own beside the table's. A mod's clothing patch repeats the path of nodes down to
// its new clothing (Male / Clothing / Torso / ... / TunicShort, by Name) so that it hangs under
// them; read by the game, that path is a second, bare copy of those nodes. The new clothing then
// inherits none of the real nodes' values (the folder its model paths are relative to, its armour
// type), draws nothing and cannot be worn, and the copies take the real nodes' names in the
// table's name index.
//
// merge_tree_patches() instead puts each patch into the table as the mod meant it:
//   - an element with a Name goes into the element of the same tag and Name under the same parent,
//     its attributes added to or replacing that element's; one the table does not have is added
//     there, whole;
//   - an element without a Name (DerivedComponents, Elements) goes into the one element of that
//     tag under the same parent when its own children have names (a list of named nodes, merged
//     one by one); a list of unnamed entries (an Elements list of SkinElements) replaces the
//     table's, as a row of a patch replaces the table's row;
//   - the patch's root (<database>) is the table's root.
// The text the game reads stays XML of the same form; comments and the declaration are kept.
// Plain code, no game calls.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace kcds::runtime::startup_tables {

// The table with every patch merged in, in the order given; nullopt when the table or a patch is
// not well-formed XML or their roots differ.
std::optional<std::string> merge_tree_patches(const std::string& table,
                                              const std::vector<std::string>& patches);

// Whether a kept patch's game path is one of an object-tree table merged by merge_tree_patches
// (Libs/Tables/Character/CharacterComponent__<name>.xml, any case).
bool is_tree_patch(const std::string& path);

// The game path of the table such a patch belongs to.
constexpr const char* kTreeTable = "Libs/Tables/Character/CharacterComponent.xml";

}  // namespace kcds::runtime::startup_tables
