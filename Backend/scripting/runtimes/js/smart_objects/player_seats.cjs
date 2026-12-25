'use strict';

// Players sit on the seats and lie on the beds of the SmartObjects scripts placed (SmartObject.spawn,
// World Architect's exports).
//
// The game shows its own "Sit" and "Lie down" on a placed bench or bed, but its sitting never
// starts there: the player's request runs the seat's own behaviour, which the game gives only the
// level's seats (live: noninteractive for about 50 ms, then nothing). So a player's press of the
// seat's key (use_bed_sit, use_bed_sleep) comes here through the built-in event 'kcds:seat'
// (Client/resources/placed_seats.cjs), and the player sits the way Npc.useObject seats an NPC,
// from the same game data (npcs/object_use.cjs): put where the game's sit-down (or lie-down)
// starts on the side they stand, the sit-down onto the seat, the seat's idle until they stand up
// (the "Stand up" hint), then the stand-up. Everything is Player.playAnimation, so every player sees
// it. A seat holds one body at a time, NPCs included.

const EVENT = 'kcds:seat';
// How near the player the seat must be (across the ground, from the seat), as the game offers
// its own hint from about there.
const REACH = 2.2;
// How far a seat may be above the player's feet (a bench's, a bed's or a high chair's seat) and
// below them (a step down) and still be on their floor. The game's use key also sends the seat
// keys, so a press at a door must not reach a seat a storey up or down: it put the player there.
const MOST_ABOVE = 2.2;
const MOST_BELOW = 1.0;
// The game's seat keys a press of which may seat the player.
const USE_ACTIONS = new Set(['use_bed_sit', 'use_bed_sleep']);
// How far off where the player looks a seat may be (the cosine of the angle, across the ground)
// and still be what the press is for: about as near the middle of the screen as the game's own
// "Sit" prompt needs it. The game's use key acts on what the player aims at: a press
// at a ladder or a chest beside a chair is not the chair's.
const MOST_OFF_AIM = Math.cos((35 * Math.PI) / 180);

// Whether a point (a seat, a table) is on the floor of feet at `feet`.
function onFloor(feet, point) {
  const above = (point.z ?? 0) - (feet.z ?? 0);
  return above <= MOST_ABOVE && -above <= MOST_BELOW;
}

// What a seated body's animations ask besides their fragment: on a chair or a bench its physics
// is off (playAnimation gravity: false) from the sit-down to the end of the stand-up, as the game's
// own seat use takes a body out of the collisions. With it, the sit-down's walk into the seat ran
// the body's capsule into the chair, which lifted it: the player sat in the air above the seat.
// After the stand-up the body is put back on the floor below it. A bed's lie-down climbs on by
// itself and keeps its physics.
function seatedBody() {
  return { gravity: false };
}

// A bench that may be sat on from either side faces the table a script placed this near it
// (metres from the seat to the table's middle, across the ground).
const TABLE_REACH = 1.3;
const TABLE_MODEL = /\/tables\//;

// How far from a seat (metres) the player stands once up.
const LEAVE_AHEAD = 0.6;

const at3 = (p) => (p ? `${p.x.toFixed(2)},${p.y.toFixed(2)},${p.z.toFixed(2)}` : '?');

// A press's direction across the ground ({ x, y } of unit length), or null.
function aim(forward) {
  if (!forward || !Number.isFinite(forward.x) || !Number.isFinite(forward.y)) {
    return null;
  }
  const length = Math.hypot(forward.x, forward.y);
  return length > 0.1 ? { x: forward.x / length, y: forward.y / length } : null;
}

// Whether `point` is ahead of a player at `feet` looking along `forward` (null: anywhere). A seat
// the player stands on or right by is ahead whichever way they look.
function ahead(feet, point, forward, far) {
  if (!forward || far < 0.5) {
    return true;
  }
  const along = ((point.x - feet.x) * forward.x + (point.y - feet.y) * forward.y) / far;
  return along >= MOST_OFF_AIM;
}

class PlayerSeats {
  // `host`: the resource host (its placed smart objects, objectUses and the players' animations).
  constructor(
    host,
    { helpers, motion, downStart, upEnd, idleOf, multiply, rotate, quaternion, log = () => {} },
  ) {
    this.host = host;
    this.log = log;
    this.helpers = helpers;
    this.motion = motion;
    this.downStart = downStart;
    this.upEnd = upEnd;
    this.idleOf = idleOf;
    this.multiply = multiply;
    this.rotate = rotate;
    this.quaternion = quaternion;
    // Player -> { object, place, key, approach, idle, leave, seatAt, end, floor, lie, phase }
    this.using = new Map();
    host.on('playerAnimationEnd', (player, fragment, reason) => this.animated(player, reason));
  }

  // A player's request from their game; false for an event that is not this module's.
  receive(player, name, payload) {
    if (name !== EVENT) {
      return false;
    }
    if (payload?.op === 'use' && USE_ACTIONS.has(payload.action)) {
      this.use(player, aim(payload.forward));
    } else if (payload?.op === 'stand') {
      this.stand(player);
    }
    return true;
  }

  // The nearest free seat or bed of a placed SmartObject within REACH of the player, on their
  // floor and in their dimension: { object, seat }, or null.
  nearest(player, forward = null, why = null) {
    const at = player.position;
    if (!at) {
      return null;
    }
    let best = null;
    const note = (reason, seat) => {
      if (why && seat && Math.hypot(seat.seatAt.x - at.x, seat.seatAt.y - at.y) <= REACH + 1) {
        why[reason] = (why[reason] ?? 0) + 1;
      }
    };
    for (const object of this.host.smartObjects.placed.values()) {
      if (object.dimension !== player.dimension) {
        continue;
      }
      let seats = [];
      try {
        seats = this.host.objectUses.seatsOf(object).seats;
      } catch {
        continue;
      }
      for (const seat of seats) {
        if (this.host.objectUses.taken.has(seat.key)) {
          note('taken', seat);
          continue;
        }
        // A work place (an alchemy table's, a smithy's) is the game's own to run: the press opens
        // its crafting there, and seating the player at it would only play the walk-in.
        if (this.helpers[seat.helperClass]?.category === 'Work') {
          continue;
        }
        if (!onFloor(at, seat.seatAt)) {
          note('other floor', seat);
          continue;
        }
        const far = Math.hypot(seat.seatAt.x - at.x, seat.seatAt.y - at.y);
        if (!ahead(at, seat.seatAt, forward, far)) {
          note('off aim', seat);
          continue;
        }
        if (far > REACH) {
          note('too far', seat);
        }
        if (far <= REACH && (best === null || far < best.far)) {
          best = { object, seat, far };
        }
      }
    }
    return best;
  }

  // The nearest alchemy table a script placed within REACH of the player, on their floor and in
  // their dimension: its station row (SmartObject placedStations), or null.
  nearestTable(player) {
    const at = player.position;
    if (!at) {
      return null;
    }
    let best = null;
    let bestFar = REACH;
    for (const station of this.host.smartObjects.placedStations('alchemy')) {
      if (station.dimension !== player.dimension || !onFloor(at, station.position)) {
        continue;
      }
      const far = Math.hypot(station.position.x - at.x, station.position.y - at.y);
      if (far <= bestFar) {
        best = station;
        bestFar = far;
      }
    }
    return best;
  }

  // Where the nearest table a script placed stands within TABLE_REACH of a seat at `seatAt`
  // (across the ground, on its floor), or null.
  tableBy(seatAt, dimension) {
    let best = null;
    let bestFar = TABLE_REACH;
    for (const prop of this.host.props?.props?.values() ?? []) {
      if (prop.dimension !== dimension || !TABLE_MODEL.test(String(prop.model ?? ''))) {
        continue;
      }
      const p = prop.position;
      if (!p || Math.abs(p.z - seatAt.z) > 1.2) {
        continue;
      }
      const far = Math.hypot(p.x - seatAt.x, p.y - seatAt.y);
      if (far < bestFar) {
        best = { x: p.x, y: p.y };
        bestFar = far;
      }
    }
    return best;
  }

  // The player sits on (or lies on) the nearest placed seat. Near no seat but a placed alchemy
  // table, their game is told to open it (the game offers no use on a table a script built; it
  // asks the server first, as at the level's own). False when nothing is near and free, or they
  // sit already.
  use(player, forward = null) {
    if (this.using.has(player) || player.knockedOut) {
      return false;
    }
    const why = {};
    const found = this.nearest(player, forward, why);
    if (!found) {
      this.log(
        `SEATS player ${player.id}: no seat at ${at3(player.position)} looking ${
          forward ? `${forward.x.toFixed(2)},${forward.y.toFixed(2)}` : 'anywhere'
        } (${JSON.stringify(why)})`,
      );
      const table = this.nearestTable(player);
      if (!table) {
        return false;
      }
      const { x, y, z } = table.position;
      this.host.emitToPlayerClient(player.id, EVENT, {
        op: 'work',
        kind: 'alchemy',
        position: { x, y, z },
      });
      return true;
    }
    const { object, seat } = found;
    const helper = this.helpers[seat.helperClass];
    // The side the player stands on: the approach whose sit-down (or lie-down) starts nearest
    // them, where the game's own animation puts the body. By the distance to the approach's place
    // alone, a bench's left and right (placed at the seat itself) won over its front, and the
    // player sat down from behind, into the wall, and got up through it.
    const at = player.position;
    const lie = helper.category === 'Lie';
    let approach = helper.approaches[0];
    let stand = null;
    let start = null;
    let bestFar = Infinity;
    for (const candidate of helper.approaches) {
      const offset = this.rotate(seat.seatTurn, candidate.at);
      const point = {
        x: seat.seatAt.x + offset.x,
        y: seat.seatAt.y + offset.y,
        z: seat.seatAt.z + offset.z,
      };
      const candidateFacing = this.multiply(seat.seatTurn, this.quaternion(candidate.turn));
      const candidateStart = this.downStart(
        candidate.down,
        seat.seatAt,
        candidateFacing,
        point,
        lie,
      );
      const from = candidateStart ? candidateStart.at : point;
      const far = Math.hypot(from.x - at.x, from.y - at.y);
      if (far < bestFar) {
        approach = candidate;
        stand = point;
        start = candidateStart ?? { at: seat.seatAt, facing: candidateFacing };
        bestFar = far;
      }
    }
    // A bench a body may sit on from either side (its front and its back, a bench with no back
    // rest) is sat on facing where the player came from: from its front, turned round when they
    // came to its back. Placed in a room, such a bench's own front is as often towards the wall as
    // not, and the sit-down's end that starts nearest the player sat them facing the wall.
    const front = helper.approaches.find((candidate) => candidate.name === 'front');
    const back = helper.approaches.find((candidate) => candidate.name === 'back');
    const motion = front ? this.motion[front.down.join('|')] : null;
    if (front && back && motion && !lie) {
      const base = this.multiply(seat.seatTurn, this.quaternion(front.turn));
      const ahead = this.rotate(base, [0, 1, 0]);
      // At a table, towards the table whichever side the player came from.
      const table = this.tableBy(seat.seatAt, object.dimension);
      const toPlayer = table
        ? { x: table.x - seat.seatAt.x, y: table.y - seat.seatAt.y }
        : { x: at.x - seat.seatAt.x, y: at.y - seat.seatAt.y };
      const end =
        ahead.x * toPlayer.x + ahead.y * toPlayer.y >= 0
          ? base
          : this.multiply(base, { x: 0, y: 0, z: 1, w: 0 });
      const [right, forwardBy, turn] = motion;
      const half = (-turn * Math.PI) / 360;
      const begin = this.multiply(end, { x: 0, y: 0, z: Math.sin(half), w: Math.cos(half) });
      const moved = this.rotate(begin, [right, forwardBy, 0]);
      approach = front;
      const offset = this.rotate(end, [0, -front.at[1], 0]);
      stand = { x: seat.seatAt.x + offset.x, y: seat.seatAt.y + offset.y, z: seat.seatAt.z };
      start = {
        at: { x: seat.seatAt.x - moved.x, y: seat.seatAt.y - moved.y, z: seat.seatAt.z },
        facing: begin,
        end,
      };
    }
    this.log(
      `SEATS player ${player.id} on ${object.name ?? object.id} place ${seat.place} from ${
        approach.name
      }` + ` (${bestFar.toFixed(2)} m to its start${forward ? '' : ', no aim'})`,
    );
    // A player's animation plays where their body is, without the fragment's own motion (the
    // sit-down's turn and its step back onto the seat never moved them): started where the game's
    // sit-down starts, the player sat down in the air before the bench, facing its wall. So the
    // body is put on the seat itself (a bed's: its mattress), turned as it sits or lies, and the
    // sit-down or lie-down plays there; its physics is off meanwhile, so the seat it stands in does
    // not lift it (seatedBody). It gets up there and is put on the floor beside it (`leave`).
    // A seat with no back to come from (a chair, a high bench) is sat on facing the way it does
    // itself: the end of the sit-down that starts nearest the player turned some chairs round, and
    // the player sat on them facing the back rest.
    // At a table, such a seat faces the table: our chairs' models do not all face the way the
    // game's seat under them does, and the player sat with their back to the table.
    const fromBack = helper.approaches.some((candidate) => candidate.name === 'back');
    let seated = fromBack
      ? start.end ?? start.facing
      : this.multiply(seat.seatTurn, this.quaternion(approach.turn));
    // A bed is lain on turned as the lie-down starts (beside it, facing it): the quarter turn the
    // game's lie-down makes on the way does not turn a player's body either, and turned as it ends
    // the player lay across the bed with the head over its side.
    if (lie && start.end) {
      seated = start.facing;
    }
    const tableAt = !fromBack && !lie ? this.tableBy(seat.seatAt, object.dimension) : null;
    if (tableAt) {
      const ahead = this.rotate(seated, [0, 1, 0]);
      if (ahead.x * (tableAt.x - seat.seatAt.x) + ahead.y * (tableAt.y - seat.seatAt.y) < 0) {
        seated = this.multiply(seated, { x: 0, y: 0, z: 1, w: 0 });
      }
    }
    start = { at: { ...seat.seatAt }, facing: seated, end: seated };
    // Up again, the body stands where it came from: towards the side the player stood on when they
    // pressed, clear of the table a bench or a chair stands at (before the seat it stood in the
    // table). Pressed from the seat itself, before it.
    const cameFrom = { x: at.x - seat.seatAt.x, y: at.y - seat.seatAt.y };
    const cameFar = Math.hypot(cameFrom.x, cameFrom.y);
    const out =
      cameFar > 0.2
        ? { x: (cameFrom.x / cameFar) * LEAVE_AHEAD, y: (cameFrom.y / cameFar) * LEAVE_AHEAD }
        : this.rotate(seated, [0, LEAVE_AHEAD, 0]);
    // On the floor the player stood on (a bed's place is its mattress).
    const leave = { x: seat.seatAt.x + out.x, y: seat.seatAt.y + out.y, z: at.z };
    const idle = this.idleOf(helper, approach);
    // The height of the floor they stand on, for the get-up off a bed.
    const floor = at.z;
    const [fragment, tags] = approach.down;
    player.position = start.at;
    player.rotation = start.facing;
    if (!player.playAnimation(fragment, { tags, lockMovement: true, ...seatedBody(lie) })) {
      return false;
    }
    this.host.objectUses.taken.set(seat.key, player);
    this.using.set(player, {
      object,
      place: seat.place,
      key: seat.key,
      approach,
      idle,
      leave,
      seatAt: seat.seatAt,
      end: start.end ?? start.facing,
      floor,
      lie,
      phase: 'sitting',
    });
    return true;
  }

  // The player stands up from their seat. False when they sit on none of these.
  stand(player) {
    const state = this.using.get(player);
    if (!state || state.phase === 'standing') {
      return false;
    }
    if (state.phase === 'sitting') {
      // Still sitting down: they stand where they are.
      this.end(player);
      player.stopAnimation({ standUp: true });
      return true;
    }
    state.phase = 'standing';
    const [fragment, tags] = state.approach.up;
    if (!player.playAnimation(fragment, { tags, lockMovement: true, ...seatedBody(state.lie) })) {
      this.end(player);
      player.stopAnimation({ standUp: true });
    }
    return true;
  }

  animated(player, reason) {
    const state = this.using.get(player);
    if (!state || reason === 'replaced') {
      return;
    }
    if (state.phase === 'sitting') {
      if (reason !== 'finished') {
        this.end(player);
        return;
      }
      state.phase = 'using';
      if (state.idle) {
        const [fragment, tags] = state.idle;
        player.playAnimation(fragment, {
          tags,
          loop: true,
          lockMovement: true,
          ...seatedBody(state.lie),
        });
      }
      this.host.emitToPlayerClient(player.id, EVENT, { op: 'seated' });
      return;
    }
    if (state.phase === 'using') {
      // The idle ended by something else (a script's animation, a hit): they are up.
      this.end(player);
      return;
    }
    if (state.phase === 'standing') {
      // The stand-up carried them out of the seat; one whose motion is not known is put out of it.
      // Off a bed they stand where the get-up ends, on the floor they lay down from: the bed's
      // place is above it (its mattress), and they were left standing on it.
      player.position = state.leave;
      player.rotation = state.end;
      this.end(player);
      player.stopAnimation();
    }
  }

  end(player) {
    const state = this.using.get(player);
    if (!state) {
      return;
    }
    this.using.delete(player);
    if (this.host.objectUses.taken.get(state.key) === player) {
      this.host.objectUses.taken.delete(state.key);
    }
    this.host.emitToPlayerClient(player.id, EVENT, { op: 'stood' });
  }

  // A placed object that goes stands its players up where they are.
  objectGone(object) {
    for (const [player, state] of [...this.using]) {
      if (state.object === object) {
        this.end(player);
        player.stopAnimation({ standUp: true });
      }
    }
  }

  // The player left: their seat is free.
  playerLeft(player) {
    const state = this.using.get(player);
    if (state) {
      this.using.delete(player);
      if (this.host.objectUses.taken.get(state.key) === player) {
        this.host.objectUses.taken.delete(state.key);
      }
    }
  }
}

module.exports = { PlayerSeats, SEAT_EVENT: EVENT };
