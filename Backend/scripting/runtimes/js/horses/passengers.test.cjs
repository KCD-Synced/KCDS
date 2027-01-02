'use strict';

// A second player behind a horse's saddle.

const test = require('node:test');
const assert = require('node:assert/strict');
const { serverFixture } = require('../../../../../Dev/testkit/guide_scenarios/fixtures.cjs');

const HERE = { x: 1, y: 1, z: 0 };

async function stable(t, { offered = false } = {}) {
  const f = serverFixture(t);
  await f.host.startAll();
  f.host.horsePassengers.offered = offered;
  const rider = f.report(7, { position: HERE });
  const friend = f.report(8, { position: HERE });
  const horse = f.host.api.Horse.spawn(HERE);
  const events = [];
  for (const name of ['horsePassengerEnter', 'horsePassengerExit']) {
    f.host.on(name, (h, player, reason) => events.push([name, h.id, player.id, reason]));
  }
  const ride = (player) =>
    f.host.updateHorse({
      id: horse.id,
      position: HERE,
      rotation: { w: 1, x: 0, y: 0, z: 0 },
      dimension: horse.dimension,
      riderId: player ? player.id : 0,
    });
  const seats = () => f.sent.filter((message) => message.op === 'playerAttach');
  const clips = () => f.sent.filter((message) => message.op === 'playerAnimation');
  return { ...f, rider, friend, horse, events, ride, seats, clips };
}

test('seatPassenger puts a player behind the saddle and unseatPassenger gets them down', async (t) => {
  const s = await stable(t);
  s.ride(s.rider);
  assert.equal(s.horse.passenger, null);
  assert.equal(s.horse.seatPassenger(s.friend), true);
  assert.equal(s.horse.passenger, s.friend);
  assert.equal(s.friend.passengerOf, s.horse);
  assert.equal(s.friend.mounted, false);
  const [seat] = s.seats();
  assert.equal(seat.id, 8);
  assert.equal(seat.target, s.horse.id);
  assert.equal(seat.horse, true);
  assert.ok(seat.forward < 0, 'behind the rider');

  assert.equal(s.horse.seatPassenger(s.friend), false, 'the seat is taken');
  assert.equal(s.friend.attachTo(s.rider), false, 'held by the horse');
  assert.equal(s.horse.unseatPassenger(), s.friend);
  assert.equal(s.horse.unseatPassenger(), null);
  assert.equal(s.seats().at(-1).target, 0);
  assert.deepEqual(s.events, [
    ['horsePassengerEnter', s.horse.id, 8, undefined],
    ['horsePassengerExit', s.horse.id, 8, 'script'],
  ]);
});

test('the seat is refused to the rider, a player far away and by a handler', async (t) => {
  const s = await stable(t);
  s.ride(s.rider);
  assert.equal(s.horse.seatPassenger(s.rider), false);
  const far = s.report(9, { position: { x: 50, y: 1, z: 0 } });
  assert.equal(s.horse.seatPassenger(far), false);
  assert.throws(() => s.horse.seatPassenger('8'), TypeError);
  s.host.on('horsePassengerEntering', () => false);
  assert.equal(s.horse.seatPassenger(s.friend), false);
  assert.equal(s.seats().length, 0);
});

test('the passenger stays when the rider gets off, and gets down on their own', async (t) => {
  const s = await stable(t);
  s.ride(s.rider);
  s.horse.seatPassenger(s.friend);
  s.ride(null);
  assert.equal(s.horse.passenger, s.friend);
  s.host.horsePassengers.unseat(s.friend, 'gotDown');
  assert.equal(s.horse.passenger, null);
  assert.equal(s.events.at(-1)[3], 'gotDown');
});

test('a rearing horse throws both', async (t) => {
  t.mock.timers.enable({ apis: ['setTimeout'] });
  const s = await stable(t);
  s.ride(s.rider);
  s.horse.seatPassenger(s.friend);
  assert.equal(s.horse.buckRider(), true);
  assert.equal(s.horse.passenger, s.friend, 'the horse only begins to rear');
  t.mock.timers.tick(2000);
  assert.equal(s.horse.passenger, null);
  assert.equal(s.events.at(-1)[3], 'thrown');
});

test('the seat ends with the horse, a knock-out, a teleport and a departure', async (t) => {
  const s = await stable(t);
  s.horse.seatPassenger(s.friend);
  s.host.playerDied(8);
  assert.equal(s.events.at(-1)[3], 'knockedOut');

  s.horse.seatPassenger(s.rider);
  s.rider.teleport({ x: 2, y: 1, z: 0 });
  assert.equal(s.events.at(-1)[3], 'moved');

  s.horse.seatPassenger(s.rider);
  s.horse.knockDown();
  assert.equal(s.events.at(-1)[3], 'horseDown');
  assert.equal(s.horse.seatPassenger(s.rider), false, 'the horse lies');

  const other = s.host.api.Horse.spawn(HERE);
  other.seatPassenger(s.rider);
  other.destroy();
  assert.equal(s.events.at(-1)[3], 'horseGone');
});

test('a player who arrives later hears of the seats', async (t) => {
  const s = await stable(t);
  s.horse.seatPassenger(s.friend);
  const before = s.seats().length;
  s.report(9, { position: HERE });
  assert.ok(s.seats().length > before);
  assert.equal(s.seats().at(-1).target, s.horse.id);
});

test('the server offers the seat of a ridden horse only when it is switched on', async (t) => {
  const off = await stable(t);
  off.ride(off.rider);
  assert.equal(off.host.horsePassengers.hints.size, 0);

  const on = await stable(t, { offered: true });
  on.ride(on.rider);
  const hint = on.host.horsePassengers.hints.get(on.horse);
  const registry = on.host.worldInteractions;
  assert.equal(registry.visibleTo(hint, on.friend), true);
  assert.equal(registry.visibleTo(hint, on.rider), false);
  registry.fired(on.friend, hint.id);
  assert.equal(on.horse.passenger, on.friend);
  assert.equal(hint.enabled, false, 'taken');
  on.ride(null);
  on.horse.unseatPassenger();
  assert.equal(hint.enabled, false, 'nobody rides it');
  on.ride(on.rider);
  assert.equal(hint.enabled, true);
});
