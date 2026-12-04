// Prefabs that hold other prefabs, built at runtime, WHGame 1.5.5.
//
// The game's runtime build of a prefab (the prefab manager's spawn, Game.SpawnPrefab) first
// compiles its template from the template's XML (its "Objects" node at + 24 of the library's
// record): entities, entity archetypes, brushes and decals; at an object of Type "Prefab" (a prefab
// placed inside it: alchemyTable_wip's candles, smithy_workshop_base's chest) the compile gives up
// and the prefab is built with nothing at all. The compile is hooked: a template with nested
// prefabs compiles from a stand-in of its "Objects" node that lists every other object (the
// template's XML is read only), so the rest of it is built as the game builds any other prefab.
//
// The XML node's calls (IXmlNode): slot 3 AddRef, 4 Release, 33 getAttr(key), 44 getChildCount,
// 45 getChild(out ref, index); the compile makes no other call on the "Objects" node.
//
// Engine thread.
#pragma once

namespace kcds::runtime::smart_objects::nested_prefabs {

using Logger = void (*)(const char* format, ...);

// False when the compile could not be hooked.
bool install(void* compile_template, Logger logger);

}  // namespace kcds::runtime::smart_objects::nested_prefabs
