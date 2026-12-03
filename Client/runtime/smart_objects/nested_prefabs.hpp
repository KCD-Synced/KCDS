// Prefabs that hold other prefabs, built at runtime, WHGame 1.5.5.
//
// The game's runtime build of a prefab (the prefab manager's spawn, Game.SpawnPrefab) first
// compiles its template from the template's XML (its "Objects" node at + 24 of the library's
// record): entities, entity archetypes, brushes and decals; at an object of Type "Prefab" (a prefab
// placed inside it: alchemyTable_wip's candles, smithy_workshop_base's chest) the compile gives up
// and the prefab is built with nothing at all. The compile is hooked: a template's nested prefabs
// are taken out of its XML before it compiles (once, as a compiled template is kept), so the rest
// of it is built as the game builds any other prefab.
//
// The XML node's calls (IXmlNode): slot 4 Release, 33 getAttr(key), 40 removeChild(ref),
// 44 getChildCount, 45 getChild(out ref, index).
//
// Engine thread.
#pragma once

namespace kcds::runtime::smart_objects::nested_prefabs {

using Logger = void (*)(const char* format, ...);

// False when the compile could not be hooked.
bool install(void* compile_template, Logger logger);

}  // namespace kcds::runtime::smart_objects::nested_prefabs
