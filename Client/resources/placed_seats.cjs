'use strict';

// A player's seat on a placed smart object, in their game (the server's side is
// Backend/scripting/runtimes/js/smart_objects/player_seats.cjs). The game client reports a press of
// the game's own seat keys ({ op: 'gameUse', action: 'use_bed_sit' | 'use_bed_sleep' }); this
// module passes it to the server through the built-in event 'kcds:seat' that scripts never see,
// and the server decides whether a placed seat is near and free. Seated, a "Stand up" hint on W
// (move_forward) shows how to stand, as on the game's own seats, and the press of W asks to.

const EVENT = 'kcds:seat';
const OWNER = 'kcds:seat';
// The key that walks forward (by its place on the keyboard): seated, a press stands the player up,
// as from the game's own seats.
const MOVE_KEYS = new Set(['w']);

class ResourcePlacedSeats {
  constructor({ send, actionHints, input }) {
    this.send = send;
    this.hints = actionHints.facade(OWNER);
    this.keys = input ? input.keyFacade(OWNER) : null;
    this.walkAway = () => this.request({ op: 'stand' });
    this.standHint = null;
  }

  // The game's seat key pressed.
  receiveUse(data) {
    if (typeof data?.action === 'string') {
      const request = { op: 'use', action: data.action };
      // Where the player looked: the server seats them only on a seat ahead of them.
      if (Number.isFinite(data.forwardX) && Number.isFinite(data.forwardY)) {
        request.forward = { x: data.forwardX, y: data.forwardY };
      }
      this.request(request);
    }
  }

  // A 'kcds:seat' message from the server: seated or stood, or a placed alchemy table to open
  // (the game client finds the table there and opens it as the game's own use does).
  receive(payload) {
    if (payload?.op === 'seated') {
      this.showStand();
    } else if (payload?.op === 'stood') {
      this.hideStand();
    } else if (payload?.op === 'work' && payload.kind === 'alchemy' && payload.position) {
      const { x, y, z } = payload.position;
      this.send({ op: 'openPlacedTable', position: { x, y, z } });
    }
  }

  showStand() {
    if (this.standHint) {
      return;
    }
    // The game's own seats show their stand-up on W only.
    this.standHint = this.hints.create({ key: 'move_forward', text: '@ui_use_standup' }, () => {
      this.request({ op: 'stand' });
    });
    // W gets them up as from the game's own seats (the hint shows it); their sitting holds the
    // game's own move action back, so the key itself is bound.
    for (const key of MOVE_KEYS) {
      this.keys?.bind(key, 'down', this.walkAway);
    }
  }

  hideStand() {
    if (this.standHint) {
      this.hints.remove(this.standHint);
      this.standHint = null;
    }
    if (this.standUseHint) {
      this.hints.remove(this.standUseHint);
      this.standUseHint = null;
    }
    for (const key of MOVE_KEYS) {
      this.keys?.unbind(key, 'down', this.walkAway);
    }
  }

  request(payload) {
    this.send({ op: 'event', name: EVENT, payload: JSON.stringify(payload) });
  }

  disconnect() {
    this.hideStand();
  }
}

module.exports = { ResourcePlacedSeats, SEAT_EVENT: EVENT };
