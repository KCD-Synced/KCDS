'use strict';

// Cooking pots a script places (CookPot.spawn): one of the game's fireplace prefabs, built as a prop
// (prefab:Fireplace/fireplace_home or fireplace_camp), whose fireplace smart object, cauldron and
// kettle trigger are the pot. Every client gives the entities of a prop's prefab the EntityGuids of
// its name and their place in the template's build, FNV-1a 64 of "kcds_prop_<id>#<place>"
// (Client/runtime/prefabs/game_prefabs.cpp entity_guid); the server names them the same:
//   - the fireplace and the cauldron by their EntityGuid in the level files' order, as the level's
//     pots are (Client/runtime/cookpot finds them by it);
//   - the pot by its kettle trigger: the client takes a trigger without a level fireplace in its
//     name by its EntityGuid, as 6b637370-0000-0000-<4 hex>-<12 hex> (Client/runtime/inventory/
//     kettles.cpp), and reports meals from it by that GUID.

// The places, in the template's build (its entities and tag points as listed, without its
// PrefabPorts), of the kettle trigger, the fireplace smart object and the cauldron.
const KINDS = Object.freeze({
  home: Object.freeze({
    template: 'Fireplace/fireplace_home',
    trigger: 6,
    fireplace: 8,
    cauldron: 19,
    camp: false,
  }),
  camp: Object.freeze({
    template: 'Fireplace/fireplace_camp',
    trigger: 1,
    fireplace: 7,
    cauldron: 15,
    camp: true,
  }),
});

const FNV_OFFSET = 0xcbf29ce484222325n;
const FNV_PRIME = 0x100000001b3n;
const MASK = (1n << 64n) - 1n;
const POT_PREFIX = '6b637370-0000-0000-';

// The EntityGuid a client gives the entity at `place` of the prefab built as prop `propId`.
function entityGuid(propId, place) {
  let hash = FNV_OFFSET;
  for (const byte of Buffer.from(`kcds_prop_${propId}#${place}`, 'utf8')) {
    hash ^= BigInt(byte);
    hash = (hash * FNV_PRIME) & MASK;
  }
  return hash === 0n ? 1n : hash;
}

// The 16 hex digits of an EntityGuid in the level files' order (its low 32 bits, bits 32 to 47,
// bits 48 to 63), as a level's pots name their fireplace and cauldron.
function levelText(guid) {
  const digits = guid.toString(16).padStart(16, '0');
  return digits.slice(8, 16) + digits.slice(4, 8) + digits.slice(0, 4);
}

// The pot GUID of a kettle trigger's EntityGuid.
function potGuidOf(guid) {
  const digits = guid.toString(16).padStart(16, '0');
  return `${POT_PREFIX}${digits.slice(0, 4)}-${digits.slice(4)}`;
}

// The catalog row of a pot placed as prop `propId` of `kind` ('home' or 'camp') at `position`.
function spawnedPot(propId, kind, position) {
  const shape = KINDS[kind];
  return Object.freeze({
    guid: potGuidOf(entityGuid(propId, shape.trigger)),
    cauldron: levelText(entityGuid(propId, shape.cauldron)),
    fireplace: levelText(entityGuid(propId, shape.fireplace)),
    camp: shape.camp,
    // A new pot is empty and cooks nothing until a script fills it.
    meal: null,
    full: false,
    position: Object.freeze({ x: position.x, y: position.y, z: position.z }),
    spawned: true,
  });
}

module.exports = { KINDS, entityGuid, levelText, potGuidOf, spawnedPot };
