'use strict';

// The third-person camera of the local player (a KCDS addition). The server's mode
// is 'allowed' (the F5 key switches between the views, the default), 'disabled' (first person
// only) or 'forced' (third person only). Its limits say how far behind the player they may put the
// camera, what the mouse wheel may do with it and when they may move freely under it; one player can have their own limits
// (player.setThirdPersonLimits), and a player's own settings only narrow them. The server tells a
// ready player's client ({ op: 'thirdPerson', id, mode, wheel, farthest, freeMovement }) when something changes
// for them and, while that is not the default, when their world is ready; a client goes back to the
// defaults when its session ends, so a newcomer only hears what differs.

const MODES = Object.freeze({ allowed: 0, disabled: 1, forced: 2 });
const WHEELS = Object.freeze({ off: 0, distance: 1, full: 2 });
const FREE_MOVEMENTS = Object.freeze({ off: 0, peace: 1, always: 2 });
const DEFAULT_LIMITS = Object.freeze({ maxDistance: 4, wheel: 'full', freeMovement: 'peace' });
const LEAST_DISTANCE = 1;
const MOST_DISTANCE = 12;

// The limits a script named, checked; a limit it left out stays out.
function readLimits(limits, caller) {
  if (limits === null || typeof limits !== 'object' || Array.isArray(limits)) {
    throw new TypeError(`${caller} takes { maxDistance, wheel, freeMovement }`);
  }
  const { maxDistance, wheel, freeMovement } = limits;
  const read = {};
  if (maxDistance !== undefined) {
    if (typeof maxDistance !== 'number') {
      throw new TypeError(`${caller}: maxDistance is a number of metres`);
    }
    if (!(maxDistance >= LEAST_DISTANCE && maxDistance <= MOST_DISTANCE)) {
      throw new RangeError(
        `${caller}: maxDistance is ${LEAST_DISTANCE} to ${MOST_DISTANCE} metres`,
      );
    }
    read.maxDistance = maxDistance;
  }
  if (wheel !== undefined) {
    if (typeof wheel !== 'string' || !Object.hasOwn(WHEELS, wheel)) {
      throw new TypeError(`${caller}: wheel is 'off', 'distance' or 'full'`);
    }
    read.wheel = wheel;
  }
  if (freeMovement !== undefined) {
    if (typeof freeMovement !== 'string' || !Object.hasOwn(FREE_MOVEMENTS, freeMovement)) {
      throw new TypeError(`${caller}: freeMovement is 'off', 'peace' or 'always'`);
    }
    read.freeMovement = freeMovement;
  }
  return read;
}

class ThirdPerson {
  constructor(host) {
    this.host = host;
    this.mode = 'allowed';
    this.limits = DEFAULT_LIMITS;
    // player -> the limits that are their own.
    this.own = new WeakMap();
  }

  limitsFor(player) {
    return Object.freeze({ ...this.limits, ...this.own.get(player) });
  }

  // What the player's client is told.
  rulesFor(player) {
    const { maxDistance, wheel, freeMovement } = this.limitsFor(player);
    return {
      mode: MODES[this.mode],
      wheel: WHEELS[wheel],
      farthest: maxDistance,
      freeMovement: FREE_MOVEMENTS[freeMovement],
    };
  }

  send(player) {
    if (!player?.ready) {
      return;
    }
    this.host.bridge.send({ op: 'thirdPerson', id: player.id, ...this.rulesFor(player) });
  }

  // Makes a change and tells the given players it changes something for.
  change(players, apply) {
    const before = [...players].map((player) => [player, JSON.stringify(this.rulesFor(player))]);
    apply();
    for (const [player, rules] of before) {
      if (JSON.stringify(this.rulesFor(player)) !== rules) {
        this.send(player);
      }
    }
  }

  arrived(player) {
    const limits = this.limitsFor(player);
    const differs = Object.keys(DEFAULT_LIMITS).some(
      (name) => limits[name] !== DEFAULT_LIMITS[name],
    );
    if (this.mode !== 'allowed' || differs) {
      this.send(player);
    }
  }

  // player.setThirdPersonLimits: the limits named are this player's own, null for the server's.
  setFor(player, limits) {
    const own = limits === null ? {} : readLimits(limits, 'Player.setThirdPersonLimits');
    this.change([player], () => this.own.set(player, own));
  }

  api() {
    const self = this;
    return Object.freeze({
      // 'allowed' (default), 'disabled' or 'forced'.
      get mode() {
        return self.mode;
      },
      setMode(mode) {
        if (typeof mode !== 'string' || !Object.hasOwn(MODES, mode)) {
          throw new TypeError("ThirdPerson.setMode takes 'allowed', 'disabled' or 'forced'");
        }
        self.change(self.host.players.values(), () => {
          self.mode = mode;
        });
      },
      // { maxDistance, wheel, freeMovement } for every player without their own.
      get limits() {
        return self.limits;
      },
      // A limit left out goes back to its default.
      setLimits(limits) {
        const read = readLimits(limits, 'ThirdPerson.setLimits');
        self.change(self.host.players.values(), () => {
          self.limits = Object.freeze({ ...DEFAULT_LIMITS, ...read });
        });
      },
    });
  }
}

module.exports = { ThirdPerson };
