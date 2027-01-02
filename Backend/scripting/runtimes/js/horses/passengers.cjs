'use strict';

// A second player on a horse, behind its saddle (Horse.seatPassenger). Every game gets
// { op: 'playerAttach', id, target, horse: true, right, forward, up, yaw } (and again when a
// player's world gets ready) and keeps the passenger's body on that horse, at the offset from where
// its rider sits. The passenger looks around and talks, and their use key gets them down
// ({ op: 'horsePassengerLeave', id } comes back).
//
// The seat does not depend on the rider: they may get off, faint or leave, and the passenger stays.
// It ends when the passenger gets down, goes down, leaves or is taken elsewhere, when the horse
// rears (Horse.buckRider), falls or goes, and by unseatPassenger.
//
// With server.json's horsePassengers on, a ridden horse with a free seat shows everyone near it a
// hint to sit up. Off by default: scripts seat passengers either way.

// From the rider's seat to the passenger's: behind the saddle, a little higher (metres).
const SEAT = Object.freeze({ right: 0, forward: -0.45, up: 0.05 });
// The seated pose, the game's own of a rider at rest; the horse's back moves the body.
const POSE = Object.freeze({ clip: 'relaxed_idle_rider_01_horse', loop: true });
const HINT = Object.freeze({ text: 'Sit behind', key: 'script_action', radius: 2.5 });
// How near the horse a player has to be (metres).
const REACH = 6;
// How long after the horse starts to rear the passenger slides off, and the game's way of getting
// up from the ground.
const THROWN_MS = 900;
const GET_UP = Object.freeze({ fragment: 'GetUp', tags: 'lying+player+lieSideLeft' });

class HorsePassengers {
  constructor(host, { offered = false } = {}) {
    this.host = host;
    // Whether the server itself offers the seat (server.json horsePassengers).
    this.offered = offered;
    // passenger -> horse, and horse -> passenger.
    this.horseBy = new Map();
    this.passengerBy = new Map();
    // horse -> the hint to sit up.
    this.hints = new Map();
  }

  horseOf(player) {
    return this.horseBy.get(player) ?? null;
  }

  passengerOf(horse) {
    return this.passengerBy.get(horse) ?? null;
  }

  // horse.seatPassenger(player): false when the seat is taken, the horse is down, or the player is
  // not there, not up, already on a horse or held by something else.
  seat(horse, player) {
    if (!player || this.host.players.get(player.id) !== player) {
      throw new TypeError('Horse.seatPassenger takes a Player');
    }
    if (!this.canSit(horse, player)) {
      return false;
    }
    if (!this.host.emit('horsePassengerEntering', horse, player)) {
      return false;
    }
    // A handler may have changed any of it.
    if (!this.canSit(horse, player)) {
      return false;
    }
    this.horseBy.set(player, horse);
    this.passengerBy.set(horse, player);
    this.send(player, horse);
    player.playAnimation('', POSE);
    this.updateHint(horse);
    this.host.emit('horsePassengerEnter', horse, player);
    return true;
  }

  canSit(horse, player) {
    const free =
      this.host.horses.get(horse.id) === horse &&
      horse.alive &&
      !horse.knockedOut &&
      !this.passengerBy.has(horse) &&
      !horse.harnessedTo;
    const able =
      player.ready &&
      !player.knockedOut &&
      player.position &&
      !player.mounted &&
      !this.horseBy.has(player) &&
      !player.attachedTo &&
      !this.host.carts.riding.has(player.id) &&
      player.dimension === horse.dimension &&
      player.map === horse.map;
    if (!free || !able) {
      return false;
    }
    const at = horse.position;
    const from = player.position;
    return Math.hypot(from.x - at.x, from.y - at.y, from.z - at.z) <= REACH;
  }

  // Ends the player's seat; false when they have none. `reason` goes to horsePassengerExit.
  unseat(player, reason) {
    const horse = this.horseBy.get(player);
    if (!horse) {
      return false;
    }
    this.horseBy.delete(player);
    this.passengerBy.delete(horse);
    this.send(player, null);
    const here = this.host.players.get(player.id) === player;
    if (here && !player.knockedOut) {
      if (reason === 'thrown') {
        const { fragment, ...options } = GET_UP;
        player.playAnimation(fragment, options);
      } else {
        player.stopAnimation();
      }
    }
    this.updateHint(horse);
    this.host.emit('horsePassengerExit', horse, player, reason);
    return true;
  }

  // The horse rears: its passenger slides off with the rider.
  rears(horse) {
    const player = this.passengerOf(horse);
    if (!player) {
      return false;
    }
    setTimeout(() => {
      if (this.horseOf(player) === horse) {
        this.unseat(player, 'thrown');
      }
    }, THROWN_MS).unref?.();
    return true;
  }

  // The horse died, was knocked out or is gone.
  horseDown(horse, reason) {
    const player = this.passengerOf(horse);
    if (player) {
      this.unseat(player, reason);
    }
  }

  horseGone(horse) {
    this.horseDown(horse, 'horseGone');
    this.hints.get(horse)?.remove();
    this.hints.delete(horse);
  }

  // A horse's rider changed: the hint is there while it is ridden.
  riderChanged(horse) {
    this.updateHint(horse);
  }

  updateHint(horse) {
    if (!this.offered) {
      return;
    }
    const wanted =
      this.host.horses.get(horse.id) === horse &&
      horse.riderId !== 0 &&
      !this.passengerBy.has(horse);
    let hint = this.hints.get(horse);
    if (!wanted) {
      hint?.setEnabled(false);
      return;
    }
    if (!hint) {
      hint = this.host.worldInteractions.add({ entity: horse, ...HINT }, (player) =>
        this.seat(horse, player),
      );
      this.hints.set(horse, hint);
    }
    this.host.worldInteractions.hideFrom(hint, [horse.riderId]);
    hint.setEnabled(true);
  }

  send(player, horse) {
    this.host.bridge.send({
      op: 'playerAttach',
      id: player.id,
      target: horse ? horse.id : 0,
      horse: horse !== null,
      right: horse ? SEAT.right : 0,
      forward: horse ? SEAT.forward : 0,
      up: horse ? SEAT.up : 0,
      yaw: 0,
    });
  }

  // A player's world is ready (again): their game hears of every seat.
  arrived() {
    for (const [player, horse] of this.horseBy) {
      this.send(player, horse);
    }
  }
}

module.exports = { HorsePassengers };
