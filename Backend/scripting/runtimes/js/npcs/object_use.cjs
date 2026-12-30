'use strict';

// Npc.useObject: an NPC sits on a seat or lies on a bed of a placed SmartObject the way the
// game's own people do, from the game's own data (Libs/SmartObjects.xml through
// smart_objects/use_helpers.json): it walks to where the helper's sit-down (or lie-down) fragment
// starts on the side of the seat's approach helper (use_motion.json), plays it onto the seat, then
// holds the seat's idle until stopUsingObject plays the stand-up. At a scribe's desk the seated
// NPC writes instead. Npc.playAnimation shows the current action to nearby players, including
// those arriving later. Each place holds one NPC at a time.
//
//   npcObjectUseStarted(npc, object, place)          once it sits, lies or starts work
//   npcObjectUseEnded(npc, object, place, reason)    'stopped' (stood up), 'blocked' (it could not
//       walk there), 'interrupted' (another order, an animation of a script, a hit, death,
//       removal) or 'refused' (its body lacks the fragment)

const HELPERS = require('../smart_objects/use_helpers.json');
const MOTION = require('../smart_objects/use_motion.json');
const { BLUEPRINTS, worldPoint } = require('../smart_objects/smart_objects.cjs');

function putDownQuill(npc, state) {
  if (state.quill) {
    const quill = state.quill;
    state.quill = null;
    npc.detachProp(quill);
  }
}

const useState = Symbol('kcds.npcObjectUse');
// How near the approach helper the walk ends, and how far out towards it (a share of the way) the
// NPC stands after it stood up.
const APPROACH_RADIUS = 0.3;
const LEAVE_SHARE = 0.45;
// A body nearer its seat than this (metres) after the stand-up was not carried out of it.
const STILL_SEATED = 0.15;

// a * b for quaternions { x, y, z, w }.
function multiply(a, b) {
  return {
    w: a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
    x: a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
    y: a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
    z: a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
  };
}

// The vector [x, y, z] turned by quaternion q.
function rotate(q, [x, y, z]) {
  const tx = 2 * (q.y * z - q.z * y);
  const ty = 2 * (q.z * x - q.x * z);
  const tz = 2 * (q.x * y - q.y * x);
  return {
    x: x + q.w * tx + (q.y * tz - q.z * ty),
    y: y + q.w * ty + (q.z * tx - q.x * tz),
    z: z + q.w * tz + (q.x * ty - q.y * tx),
  };
}

const quaternion = ([x, y, z, w]) => ({ x, y, z, w });

// The levels' seats, beds and work places (smart_objects/level_places.json, built by
// Dev/tools/smart_objects/build_level_places.py): read the first time a script asks.
let levelPlacesLoaded = null;
// Places a server adds for a level (level-places.json in the resources folder): the beds and seats
// of a map the game's tables have none of, such as the KCD1 map's, made from the player's own files.
const addedPlaces = new Map();
function levelPlaceRowsOf(level) {
  levelPlacesLoaded ??= require('../smart_objects/level_places.json');
  return [...(levelPlacesLoaded[level] ?? []), ...(addedPlaces.get(level) ?? [])];
}

// The rows of level-places.json ({ "<level>": [[guid, helperClass, x, y, z, qx, qy, qz, qw]] }),
// as level_places.json writes them; a row of an unknown helper class or not of numbers is left
// out. The number of rows taken.
function addLevelPlaces(byLevel) {
  addedPlaces.clear();
  let count = 0;
  for (const [level, rows] of Object.entries(byLevel ?? {})) {
    if (!Array.isArray(rows)) {
      continue;
    }
    const kept = rows.filter(
      (row) =>
        Array.isArray(row) &&
        row.length === 9 &&
        typeof row[0] === 'string' &&
        Object.hasOwn(HELPERS, row[1]) &&
        row.slice(2).every((n) => typeof n === 'number' && Number.isFinite(n)),
    );
    addedPlaces.set(level, kept);
    count += kept.length;
  }
  return count;
}
// How far SmartObject.levelPlaces looks at most, and how many it answers.
const LEVEL_PLACES_RADIUS = 100;
const LEVEL_PLACES_MOST = 64;
// The catalog row behind a level place's handle.
const levelPlaceRows = new WeakMap();
// A helper class's kind of place, as levelPlaces names it.
const KINDS = { Lie: 'bed', Work: 'work' };

// Two sit-down or lie-down starts closer in distance to the approach helper than this (metres) are
// a tie.
const START_TIE = 0.01;

// A turn by `degrees` counter-clockwise about the up axis.
function yawTurn(degrees) {
  const half = (degrees * Math.PI) / 360;
  return { x: 0, y: 0, z: Math.sin(half), w: Math.cos(half) };
}

// Where the game's own sit-down or lie-down `down` starts so that it ends on the seat at `seatAt`:
// the fragment moves and turns the body (use_motion.json), so it starts that motion back from the
// seat. The body ends facing the seat's way or the opposite one (a bed is lain on across its
// helper); of the two, the start on the side of the approach helper `stand` is the one the game
// uses. When the approach helper is on the seat itself (a bench bed's sides) both starts are the
// same distance away and rounding picked one: a lie-down (`lie`) then ends the opposite way, as a
// bed whose approach helpers stand off it always does, so the body does not lie with its head off
// the bench. Null for a fragment whose motion is not known.
function downStart(down, seatAt, facing, stand, lie = false) {
  const motion = MOTION[down.join('|')];
  if (!motion) {
    return null;
  }
  const [right, forward, turn] = motion;
  const starts = [];
  for (const end of [facing, multiply(facing, yawTurn(180))]) {
    const begin = multiply(end, yawTurn(-turn));
    const moved = rotate(begin, [right, forward, 0]);
    const at = { x: seatAt.x - moved.x, y: seatAt.y - moved.y, z: seatAt.z };
    const distance = Math.hypot(at.x - stand.x, at.y - stand.y);
    starts.push({ at, facing: begin, end, distance });
  }
  const [same, opposite] = starts;
  if (Math.abs(same.distance - opposite.distance) < START_TIE) {
    return lie ? opposite : same;
  }
  return same.distance < opposite.distance ? same : opposite;
}

// The idle a body holds on a seat approached from `approach`: the helper's own for that side, else
// its idle for no side. A bed the game's data gives only a sitting idle for no side (a high bed:
// the game's own sleepers get their lying from the bed's behaviour) is lain on in the lying its
// get-up starts from (its tags without the side the body lay down from), or the body sat up on it
// once it lay down.
function idleOf(helper, approach) {
  const own = helper.idle[approach.name];
  if (own) {
    return own;
  }
  const none = helper.idle.none ?? Object.values(helper.idle)[0];
  if (helper.category !== 'Lie' || (none && none[0] !== 'SittingIdle')) {
    return none;
  }
  const tags = approach.up[1]
    .split('+')
    .filter((tag) => !tag.startsWith('lieSide'))
    .join('+');
  return ['Lying', tags];
}

// Where the game's own stand-up or get-up `up` ends, from the seat at `seatAt` with the body
// turned `seated`: the fragment's motion (use_motion.json) from there. Null for a fragment whose
// motion is not known.
function upEnd(up, seatAt, seated) {
  const motion = MOTION[up.join('|')];
  if (!motion) {
    return null;
  }
  const [right, forward, turn] = motion;
  const moved = rotate(seated, [right, forward, 0]);
  return {
    at: { x: seatAt.x + moved.x, y: seatAt.y + moved.y, z: seatAt.z },
    facing: multiply(seated, yawTurn(turn)),
  };
}

class ObjectUses {
  constructor(host) {
    this.host = host;
    // "<object id>:<place>", or "level:<guid>" for a level place -> the NPC on it.
    this.taken = new Map();
    // A level place's handle by its GUID (SmartObject.levelPlaces gives the same one each time).
    this.levelPlaceHandles = new Map();
    host.on('npcIntentDone', (npc, status) => this.walked(npc, status));
    host.on('npcAnimationEnd', (npc, fragment, reason) => this.animated(npc, fragment, reason));
    host.on('npcDeath', (npc) => this.end(npc, 'interrupted'));
    host.on('npcDestroy', (npc) => this.end(npc, 'interrupted'));
  }

  // The seats and beds of a placed object, by place: [{ place, category, free }].
  places(object) {
    return this.seatsOf(object).seats.map(({ place, key, helperClass }) => ({
      place,
      category: HELPERS[helperClass].category,
      free: !this.taken.has(key),
    }));
  }

  // What useObject can use of `object`: a SmartObject a script placed (its seats, beds and work
  // places by place) or a place of the level (SmartObject.levelPlaces, its one place 0). { name,
  // dimension, seats: [{ place, key, helperClass, seatAt, seatTurn }] }, dimension null for the
  // level's (every world has them).
  seatsOf(object) {
    const row = object !== null && typeof object === 'object' ? levelPlaceRows.get(object) : null;
    if (row) {
      const [guid, helperClass, x, y, z, qx, qy, qz, qw] = row;
      return {
        name: `the level's place ${guid}`,
        dimension: null,
        seats: [
          {
            place: 0,
            key: `level:${guid}`,
            helperClass,
            seatAt: { x, y, z },
            seatTurn: { x: qx, y: qy, z: qz, w: qw },
          },
        ],
      };
    }
    const placed = object && this.host.smartObjects.placed.get(object.id);
    if (!placed || placed !== object) {
      throw new TypeError(
        'useObject takes a SmartObject from SmartObject.spawn or a place from SmartObject.levelPlaces',
      );
    }
    const blueprint = BLUEPRINTS.get(object.blueprint.toLowerCase());
    return {
      name: object.blueprint,
      dimension: object.dimension,
      seats: blueprint.uses
        .filter(([, , , helper]) => HELPERS[helper])
        .map(([place, at, turn, helperClass]) => ({
          place,
          key: `${object.id}:${place}`,
          helperClass,
          seatAt: worldPoint(object, at),
          seatTurn: multiply(object.facing, quaternion(turn)),
        })),
    };
  }

  // SmartObject.levelPlaces: the level's seats, beds and work places within `radius` metres of
  // `position` (across the ground), nearest first, at most LEVEL_PLACES_MOST of them.
  levelPlaces(position, radius = 10) {
    if (
      position === null ||
      typeof position !== 'object' ||
      ![position.x, position.y].every((n) => typeof n === 'number' && Number.isFinite(n))
    ) {
      throw new TypeError('SmartObject.levelPlaces: position must be { x, y, z }');
    }
    if (typeof radius !== 'number' || !(radius > 0) || radius > LEVEL_PLACES_RADIUS) {
      throw new RangeError(
        `SmartObject.levelPlaces: radius is more than 0 and at most ${LEVEL_PLACES_RADIUS} m`,
      );
    }
    const rows = levelPlaceRowsOf(this.host.smartObjects.level());
    const near = [];
    for (const row of rows) {
      const far = Math.hypot(row[2] - position.x, row[3] - position.y);
      if (far <= radius) {
        near.push([far, row]);
      }
    }
    near.sort((a, b) => a[0] - b[0]);
    return near.slice(0, LEVEL_PLACES_MOST).map(([, row]) => this.levelPlace(row));
  }

  // The level's place of a GUID (its handle), or null when the level has none of it.
  levelPlaceByGuid(guid) {
    const row = levelPlaceRowsOf(this.host.smartObjects.level()).find((one) => one[0] === guid);
    return row ? this.levelPlace(row) : null;
  }

  // One handle a level place keeps (the same object every time, so a script can compare them).
  levelPlace(row) {
    let place = this.levelPlaceHandles.get(row[0]);
    if (!place) {
      const uses = this;
      place = Object.freeze({
        guid: row[0],
        kind: KINDS[HELPERS[row[1]].category] ?? 'seat',
        position: Object.freeze({ x: row[2], y: row[3], z: row[4] }),
        // How the place is turned (its seat or bed helper's facing), as the game's tables have it.
        rotation: Object.freeze({ x: row[5], y: row[6], z: row[7], w: row[8] }),
        get free() {
          return !uses.taken.has(`level:${row[0]}`);
        },
      });
      this.levelPlaceHandles.set(row[0], place);
      levelPlaceRows.set(place, row);
    }
    return place;
  }

  // Npc.useObject(object, { place?, side? }). False when no seat of it is free, the place is
  // taken, the NPC is dead, or it uses something already.
  use(npc, object, options = {}) {
    if (options === null || typeof options !== 'object') {
      throw new TypeError('useObject options must be an object');
    }
    const target = this.seatsOf(object);
    const usable = target.seats;
    if (usable.length === 0) {
      throw new TypeError(`useObject: ${target.name} has no seat or bed`);
    }
    if (options.place !== undefined && !usable.some(({ place }) => place === options.place)) {
      throw new RangeError(
        `useObject: ${target.name} has no seat or bed at place ${options.place}`,
      );
    }
    if (
      !npc.alive ||
      npc[useState] ||
      (target.dimension !== null && npc.dimension !== target.dimension)
    ) {
      return false;
    }
    const seat = usable.find(
      ({ place, key }) =>
        (options.place === undefined || place === options.place) && !this.taken.has(key),
    );
    if (!seat) {
      return false;
    }
    const { place, key, helperClass, seatAt, seatTurn } = seat;
    const helper = HELPERS[helperClass];
    const approach =
      options.side === undefined
        ? helper.approaches[0]
        : helper.approaches.find((candidate) => candidate.name === options.side);
    if (!approach) {
      throw new RangeError(
        `useObject: a seat of ${target.name} is approached from ` +
          helper.approaches.map((candidate) => `'${candidate.name}'`).join(', '),
      );
    }
    // Where its approach helper is, and how the seat faces.
    const offset = rotate(seatTurn, approach.at);
    const stand = { x: seatAt.x + offset.x, y: seatAt.y + offset.y, z: seatAt.z + offset.z };
    // Where it stands up to: out of the seat towards the side it came from.
    const leave = {
      x: seatAt.x + offset.x * LEAVE_SHARE,
      y: seatAt.y + offset.y * LEAVE_SHARE,
      z: seatAt.z + offset.z * LEAVE_SHARE,
    };
    const facing = multiply(seatTurn, quaternion(approach.turn));
    // It walks to where the game's sit-down starts; without its motion, onto the seat itself.
    const lie = helper.category === 'Lie';
    const start = downStart(approach.down, seatAt, facing, stand, lie) ?? {
      at: seatAt,
      facing,
      end: facing,
    };
    const idle = idleOf(helper, approach);
    this.taken.set(key, npc);
    const state = {
      object,
      place,
      key,
      approach,
      idle,
      scribing: helperClass === 'scribingTable',
      start,
      seatAt,
      leave,
      phase: 'walking',
      ordering: true,
    };
    npc[useState] = state;
    const walkTo = start.at === seatAt ? stand : start.at;
    const walking = npc.moveTo(walkTo, { speed: 'walk', radius: APPROACH_RADIUS });
    state.ordering = false;
    if (!walking) {
      // No walk there (the approach point is off the map): the seat stays free.
      npc[useState] = undefined;
      this.taken.delete(key);
      return false;
    }
    return true;
  }

  // Npc.stopUsingObject: it stands up (or stops walking there). False when it uses nothing.
  stop(npc) {
    const state = npc[useState];
    if (!state) {
      return false;
    }
    if (state.phase === 'walking' || state.phase === 'sitting') {
      // Stopping on the way, or while it sits down: it ends where it is.
      if (state.phase === 'walking') {
        this.host.npcs.endOrder(npc);
      } else {
        state.phase = 'ending';
        npc.stopAnimation();
      }
      this.end(npc, 'stopped');
      return true;
    }
    if (state.phase === 'using' && state.scribing) {
      state.phase = 'puttingQuill';
      putDownQuill(npc, state);
      // A propDestroy handler can give the NPC another order.
      if (npc[useState] === state && state.phase === 'puttingQuill') {
        npc.playAnimation('TranscribingOut');
      }
    } else if (state.phase === 'using' || state.phase === 'takingQuill') {
      this.stand(npc, state);
    }
    return true;
  }

  stand(npc, state) {
    state.phase = 'standing';
    const [fragment, tags] = state.approach.up;
    npc.playAnimation(fragment, { tags });
  }

  // What the NPC uses now: { object, place }, or null.
  current(npc) {
    const state = npc[useState];
    return state ? { object: state.object, place: state.place } : null;
  }

  // Whether the NPC is still on its way to what it uses (not yet sitting or lying).
  walking(npc) {
    return npc[useState]?.phase === 'walking';
  }

  walked(npc, status) {
    const state = npc[useState];
    if (!state || state.phase !== 'walking') {
      return;
    }
    if (status !== 'reached') {
      this.end(npc, 'blocked');
      return;
    }
    // Exactly where the sit-down starts, then the sit-down, which carries it onto the seat. The
    // walk ends first, or the body would walk on from there.
    this.host.npcs.endOrder(npc);
    npc.position = state.start.at;
    npc.rotation = state.start.facing;
    state.phase = 'sitting';
    const [fragment, tags] = state.approach.down;
    npc.playAnimation(fragment, { tags });
  }

  animated(npc, fragment, reason) {
    const state = npc[useState];
    if (!state) {
      return;
    }
    if (state.scribing && state.phase !== 'walking' && state.phase !== 'ending') {
      // Stopping replaces either the writing loop or the unfinished reach for the quill.
      if (
        reason === 'replaced' &&
        ((state.phase === 'puttingQuill' && fragment === 'TranscribingLoop') ||
          (state.phase === 'standing' && fragment === 'TranscribingIn'))
      ) {
        return;
      }
      if (reason !== 'finished') {
        this.end(npc, reason === 'refused' ? 'refused' : 'interrupted');
        return;
      }
    }
    if (state.phase === 'puttingQuill') {
      this.stand(npc, state);
      return;
    }
    if (state.phase === 'sitting' || state.phase === 'takingQuill') {
      if (reason !== 'finished') {
        this.end(npc, reason === 'refused' ? 'refused' : 'interrupted');
        return;
      }
      // The sit-down's motion carries the body onto the seat in the simulator's game, but an NPC's
      // place is the server's: the body is put where the sit-down ends, on the seat and turned as
      // the fragment leaves it, so every game shows it seated there (it sat in the air beside a
      // bench, as far from it as the sit-down moves, 1 to 2.5 m).
      if (state.phase === 'sitting') {
        npc.position = state.seatAt;
        npc.rotation = state.start.end;
        // The helper seats the scribe. Writing is a separate action in that stance.
        if (state.scribing) {
          state.phase = 'takingQuill';
          npc.playAnimation('TranscribingIn');
          return;
        }
      }
      if (state.scribing) {
        try {
          state.quill = npc.attachProp({ model: 'quill', hand: 'right' });
        } catch (error) {
          this.host.log?.(`Cannot attach the scribe's quill: ${error.message}`);
        }
        // A propSpawn handler may already have stopped the work or sent the NPC elsewhere.
        if (npc[useState] !== state || state.phase !== 'takingQuill') {
          putDownQuill(npc, state);
          return;
        }
        npc.playAnimation('TranscribingLoop', { loop: true });
      } else if (state.idle) {
        const [fragment, tags] = state.idle;
        npc.playAnimation(fragment, { tags, loop: true });
      }
      state.phase = 'using';
      this.host.emit('npcObjectUseStarted', npc, state.object, state.place);
      return;
    }
    if (state.phase === 'using') {
      // Its idle ended by something else than stopUsingObject: a script's animation, a hit.
      this.end(npc, 'interrupted');
      return;
    }
    if (state.phase === 'standing' && reason !== 'replaced') {
      // A body its simulator's stand-up carried out of the seat stays where the game put it. One
      // still at the seat (the motion reached no game) is put where the stand-up ends; one whose
      // motion is not known, out of it towards the side it came from.
      const at = npc.position;
      const seat = state.seatAt;
      if (Math.hypot(at.x - seat.x, at.y - seat.y) < STILL_SEATED) {
        const out = upEnd(state.approach.up, seat, state.start.end);
        if (out) {
          npc.position = out.at;
          npc.rotation = out.facing;
        } else {
          npc.position = state.leave;
        }
      }
      this.end(npc, 'stopped');
    }
  }

  // A script's order (moveTo, follow, flee, patrol, attack) ends the use first; one sitting or
  // lying stands where it is.
  ordered(npc) {
    const state = npc[useState];
    if (!state || state.ordering) {
      return;
    }
    if (state.phase === 'using' || (state.scribing && state.phase !== 'walking')) {
      state.phase = 'ending';
      npc.stopAnimation();
    }
    this.end(npc, 'interrupted');
  }

  end(npc, reason) {
    const state = npc[useState];
    if (!state) {
      return;
    }
    npc[useState] = undefined;
    this.taken.delete(state.key);
    putDownQuill(npc, state);
    this.host.emit('npcObjectUseEnded', npc, state.object, state.place, reason);
  }

  // A placed object that goes ends every use of it: its NPCs stand up where they are.
  objectGone(object) {
    // Players on it first (smart_objects/player_seats.cjs): they share these seats.
    this.host.playerSeats?.objectGone(object);
    for (const [key, npc] of [...this.taken]) {
      if (key.startsWith(`${object.id}:`)) {
        if (npc[useState]?.phase === 'using') {
          npc.stopAnimation();
        }
        this.end(npc, 'interrupted');
      }
    }
  }
}

module.exports = {
  ObjectUses,
  addLevelPlaces,
  // The seat data and geometry a player's seat uses too (smart_objects/player_seats.cjs).
  seatGeometry: {
    helpers: HELPERS,
    motion: MOTION,
    downStart,
    upEnd,
    idleOf,
    multiply,
    rotate,
    quaternion,
  },
};
