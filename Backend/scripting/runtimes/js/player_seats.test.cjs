'use strict';

// A player on a placed smart object's seat: their press of the game's seat key, the sit-down, the
// idle, the stand-up (smart_objects/player_seats.cjs).
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { ResourceHost } = require('./host.cjs');

async function started() {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-seats-'));
  const output = [];
  const host = new ResourceHost(root, {
    entityIds: { first: 4097, count: 2048 },
    send: (e) => output.push(e),
    log: () => {},
  });
  await host.startAll();
  const { SmartObject } = host.makeAPI();
  const player = host.updatePlayer({
    id: 7,
    nickname: 'Henry',
    ready: true,
    position: { x: 5.3, y: 1.2, z: 0 },
    rotation: { w: 1, x: 0, y: 0, z: 0 },
  });
  const orders = () => output.filter((e) => e.op === 'animation' && e.kind === 'play');
  const told = () =>
    output
      .filter((e) => e.op === 'clientEvent' || (e.op === 'event' && e.name === 'kcds:seat'))
      .map((e) => e);
  const finish = () => {
    const last = orders().at(-1);
    host.playerAnimations.report(player, {
      id: 7,
      request: last.request,
      reason: 'finished',
      exit: '',
    });
  };
  const press = (action = 'use_bed_sit') =>
    host.playerSeats.receive(player, 'kcds:seat', { op: 'use', action });
  return { host, output, SmartObject, player, orders, told, finish, press };
}

test('a press near a placed alchemy table opens it in the player game, not a seat', async () => {
  const { host, SmartObject, player, orders, press } = await started();
  const told = [];
  host.emitToPlayerClient = (id, name, payload) => told.push({ id, name, payload });
  const table = SmartObject.spawn({
    blueprint: 'profession/apothecary/alchemyTable',
    position: [5, 1, 0],
  });
  const before = orders().length;
  // The game's use key also sends the seat keys; at a work place none of them seats the player,
  // and their game is told to open the table where its station stands.
  assert.equal(press('use_bed_sit'), true);
  assert.equal(orders().length, before);
  assert.deepEqual(told, [
    {
      id: 7,
      name: 'kcds:seat',
      payload: { op: 'work', kind: 'alchemy', position: { x: 5, y: 1, z: 0 } },
    },
  ]);
  // Out of reach, nothing.
  player.position = { x: 9, y: 1, z: 0 };
  told.length = 0;
  press('use_bed_sit');
  assert.deepEqual(told, []);
  assert.equal(host.playerSeats.using.has(player), false);
  assert.deepEqual(
    host.objectUses.places(table).map((place) => place.free),
    [true],
  );
  // An NPC still works there (Npc.useObject takes every place).
  assert.equal(host.objectUses.places(table)[0].category, 'Work');
});

test('a press of the seat key near a placed bench seats the player with the game fragments', async () => {
  const { host, SmartObject, player, orders, finish, press } = await started();
  const bench = SmartObject.spawn({ blueprint: 'Bench/bench_2places_low', position: [5, 0, 0] });
  assert.equal(press(), true);
  // Put on the seat itself, turned as it sits (a player's animation has no motion of its own to
  // carry them there), then the sit-down with the movement held and the body out of the physics.
  assert.ok(Math.abs(player.position.x - 5.35) < 1e-3 && Math.abs(player.position.y) < 1e-3);
  let order = orders().at(-1);
  assert.equal(order.fragment, 'SitDown');
  assert.equal(order.tags, 'sitSideFront+sitPlaceBench+noTable');
  assert.equal(order.lockMovement, true);
  assert.equal(order.noGravity, true);
  // The nearer seat (at 5.35, listed first) is taken, for NPCs as well.
  assert.deepEqual(
    host.objectUses.places(bench).map((place) => place.free),
    [false, true],
  );
  finish();
  order = orders().at(-1);
  assert.equal(order.fragment, 'SittingIdle');
  assert.equal(order.loop, true);
  // Seated: the player's game shows the stand-up hint.
  assert.equal(host.playerSeats.using.get(player).phase, 'using');
  // Standing up: the game's stand-up, then the seat is free again.
  assert.equal(host.playerSeats.receive(player, 'kcds:seat', { op: 'stand' }), true);
  assert.equal(orders().at(-1).fragment.length > 0, true);
  finish();
  assert.equal(host.playerSeats.using.has(player), false);
  assert.deepEqual(
    host.objectUses.places(bench).map((place) => place.free),
    [true, true],
  );
});

test('a press seats the player only on a seat ahead of where they look', async () => {
  const { host, SmartObject, player, orders } = await started();
  SmartObject.spawn({ blueprint: 'Bench/bench_2places_low', position: [5, 0, 0] });
  // The bench is behind them (they look away from it, at a ladder or a chest): no seat.
  const away = { op: 'use', action: 'use_bed_sit', forward: { x: 0, y: 1 } };
  assert.equal(host.playerSeats.receive(player, 'kcds:seat', away), true);
  assert.equal(host.playerSeats.using.has(player), false);
  assert.equal(orders().length, 0);
  // Looking at it, they sit, from the side they stand on.
  const at = { op: 'use', action: 'use_bed_sit', forward: { x: 0, y: -1 } };
  assert.equal(host.playerSeats.receive(player, 'kcds:seat', at), true);
  assert.equal(host.playerSeats.using.has(player), true);
  assert.equal(orders().at(-1).tags, 'sitSideFront+sitPlaceBench+noTable');
});

test('nothing happens far from a placed seat, for another key, or for a level seat', async () => {
  const { host, SmartObject, player, orders, press } = await started();
  SmartObject.spawn({ blueprint: 'Bench/bench_2places_low', position: [50, 0, 0] });
  assert.equal(press(), true, "the event is the module's own");
  assert.equal(host.playerSeats.using.has(player), false);
  assert.equal(host.playerSeats.receive(player, 'kcds:seat', { op: 'use', action: 'use' }), true);
  assert.equal(host.playerSeats.using.has(player), false);
  assert.equal(orders().length, 0);
  // Another built-in event is not this module's.
  assert.equal(host.playerSeats.receive(player, 'kcds:tabletop', { op: 'sit' }), false);
});

test('a press reaches no seat or table a storey up or down', async () => {
  const { host, SmartObject, player, orders, press } = await started();
  const told = [];
  host.emitToPlayerClient = (id, name, payload) => told.push({ id, name, payload });
  // A cellar under a house: a bench on the ground floor and a chair upstairs, right above the
  // player at a door, and a table a storey up.
  SmartObject.spawn({ blueprint: 'Bench/bench_2places_low', position: [5, 1, 5] });
  SmartObject.spawn({ blueprint: 'Chair/chair_low', position: [5.3, 1.2, 10] });
  SmartObject.spawn({ blueprint: 'profession/apothecary/alchemyTable', position: [5, 1, 5] });
  press('use_bed_sit');
  assert.equal(host.playerSeats.using.has(player), false);
  assert.equal(orders().length, 0);
  assert.deepEqual(told, []);
  // A step down to the seat is still the player's floor.
  player.position = { x: 5.3, y: 1.2, z: 5.6 };
  press('use_bed_sit');
  assert.equal(host.playerSeats.using.has(player), true);
});

test('a player lies on a high bed until they get up, then stands beside it on the floor', async () => {
  const { host, SmartObject, player, orders, finish, press } = await started();
  SmartObject.spawn({ blueprint: 'Bed/bed_high', position: [5, 1, 0] });
  assert.equal(press('use_bed_sleep'), true);
  assert.equal(orders().at(-1).fragment, 'LieDown');
  finish();
  // The game's data gives a high bed only a sitting idle: they lie on instead of sitting up.
  let order = orders().at(-1);
  assert.equal(order.fragment, 'Lying');
  assert.equal(order.tags, 'lying');
  assert.equal(order.loop, true);
  // Standing up: the get-up, then they stand where it ends, on the floor, not on the mattress.
  player.position = { x: 5, y: 1, z: 0.6 };
  assert.equal(host.playerSeats.receive(player, 'kcds:seat', { op: 'stand' }), true);
  assert.equal(orders().at(-1).fragment, 'GetUp');
  finish();
  assert.equal(host.playerSeats.using.has(player), false);
  assert.equal(player.position.z, 0);
  assert.ok(Math.hypot(player.position.x - 5, player.position.y - 1) > 0.5);
});

test('a placed seat holds one body, and its removal stands the player up', async () => {
  const { host, SmartObject, player, finish, press } = await started();
  const bench = SmartObject.spawn({ blueprint: 'Bench/bench_1place_low', position: [5, 0, 0] });
  const npc = host.npcs.Npc.create({ position: { x: 5, y: 3, z: 0 } });
  assert.equal(press(), true);
  finish();
  assert.equal(npc.useObject(bench), false, 'the player sits there');
  bench.destroy();
  assert.equal(host.playerSeats.using.has(player), false);
});

test('a player who leaves frees the seat', async () => {
  const { host, SmartObject, press } = await started();
  const bench = SmartObject.spawn({ blueprint: 'Bench/bench_1place_low', position: [5, 0, 0] });
  press();
  assert.deepEqual(
    host.objectUses.places(bench).map((place) => place.free),
    [false],
  );
  host.disconnect(7);
  assert.deepEqual(
    host.objectUses.places(bench).map((place) => place.free),
    [true],
  );
});
