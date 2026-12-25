'use strict';

// Player.setLeadRope: a rope from a joint of the player's body to a joint of another body (a
// player, an NPC or a horse), which every client draws each frame, a player who joins later too.
// The NetworkPlayer field `leadRope` carries it as "<target>|<from>|<to>|<length>"
// (kcd2s/integration/lead_rope.hpp), "" for none.

const LENGTH_MIN = 0.5;
const LENGTH_MAX = 20;
const LENGTH_DEFAULT = 2.5;
const JOINT_MAX = 48;
const HANDS = Object.freeze({ right: 'RightHand', left: 'LeftHand' });
const OPTIONS = new Set(['from', 'to', 'length']);

function jointOf(value, fallback, what) {
  if (value === undefined) {
    return fallback;
  }
  const joint = HANDS[value] ?? value;
  if (
    typeof joint !== 'string' ||
    joint.length === 0 ||
    joint.length > JOINT_MAX ||
    !/^[\x20-\x7e]+$/.test(joint) ||
    joint.includes('|')
  ) {
    throw new TypeError(`Player.setLeadRope ${what} must be 'right', 'left' or a joint's name`);
  }
  return joint;
}

// The rope of setLeadRope's target and options: { target, from, to, length }. Throws for
// anything else.
function leadRopeOf(target, options = {}) {
  const id = typeof target === 'number' ? target : target?.id;
  if (!Number.isInteger(id) || id < 1 || id > 0xffffffff) {
    throw new TypeError('Player.setLeadRope target must be a Player, an Npc, a Horse or null');
  }
  if (options === null || typeof options !== 'object') {
    throw new TypeError('Player.setLeadRope options must be an object');
  }
  for (const key of Object.keys(options)) {
    if (!OPTIONS.has(key)) {
      throw new TypeError(`unknown Player.setLeadRope option ${key}`);
    }
  }
  const length = options.length ?? LENGTH_DEFAULT;
  if (typeof length !== 'number' || !(length >= LENGTH_MIN && length <= LENGTH_MAX)) {
    throw new RangeError(`Player.setLeadRope length is ${LENGTH_MIN} to ${LENGTH_MAX} metres`);
  }
  return {
    target: id,
    from: jointOf(options.from, 'RightHand', 'from'),
    to: jointOf(options.to, 'Spine', 'to'),
    length,
  };
}

function leadRopeField(rope) {
  return `${rope.target}|${rope.from}|${rope.to}|${rope.length.toFixed(2)}`;
}

// Horse.setTether and Npc.setTether: a rope from a joint of the body (its head by default) to a
// point in the world, which every client draws each frame. The NetworkHorse and NetworkNpc field
// `tether` carries it as "<joint>|<x>|<y>|<z>|<length>" (kcd2s/integration/lead_rope.hpp), the
// joint "" for the head, "" for none.
const TETHER_LENGTH_DEFAULT = 2;
const TETHER_FARTHEST = 100000;
const TETHER_OPTIONS = new Set(['at', 'length']);

// The tether of setTether's point and options: { at, position, length }. Throws for anything
// else. `what` names the method in messages ('Horse.setTether').
function tetherOf(point, options = {}, what = 'setTether') {
  const coordinate = (v) =>
    typeof v === 'number' && Number.isFinite(v) && Math.abs(v) <= TETHER_FARTHEST;
  if (
    point === null ||
    typeof point !== 'object' ||
    !['x', 'y', 'z'].every((k) => coordinate(point[k]))
  ) {
    throw new TypeError(`${what} point must be a position { x, y, z } or null`);
  }
  if (options === null || typeof options !== 'object') {
    throw new TypeError(`${what} options must be an object`);
  }
  for (const key of Object.keys(options)) {
    if (!TETHER_OPTIONS.has(key)) {
      throw new TypeError(`unknown ${what} option ${key}`);
    }
  }
  const length = options.length ?? TETHER_LENGTH_DEFAULT;
  if (typeof length !== 'number' || !(length >= LENGTH_MIN && length <= LENGTH_MAX)) {
    throw new RangeError(`${what} length is ${LENGTH_MIN} to ${LENGTH_MAX} metres`);
  }
  const at = options.at ?? '';
  if (
    typeof at !== 'string' ||
    at.length > JOINT_MAX ||
    !/^[\x20-\x7e]*$/.test(at) ||
    at.includes('|')
  ) {
    throw new TypeError(`${what} at must be a joint's name`);
  }
  return { at, position: { x: point.x, y: point.y, z: point.z }, length };
}

function tetherField(tether) {
  const { x, y, z } = tether.position;
  return [tether.at, x.toFixed(2), y.toFixed(2), z.toFixed(2), tether.length.toFixed(2)].join('|');
}

module.exports = {
  leadRopeOf,
  leadRopeField,
  tetherOf,
  tetherField,
  LENGTH_MIN,
  LENGTH_MAX,
};
