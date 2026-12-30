'use strict';

// ThirdPerson: the server decides whether players may switch to the third-person
// camera, must stay in first person or must stay in third person, how far behind them the camera
// may stand and what the mouse wheel may do with it.

const test = require('node:test');
const assert = require('node:assert/strict');
const { serverFixture } = require('../../../../Dev/testkit/guide_scenarios/fixtures.cjs');

function modeOrders(f) {
  return f.sent
    .filter((message) => message.op === 'thirdPerson')
    .map(({ op, id, mode }) => ({ op, id, mode }));
}

function limitOrders(f) {
  return f.sent
    .filter((message) => message.op === 'thirdPerson')
    .map(({ id, wheel, farthest }) => ({ id, wheel, farthest }));
}

test('ThirdPerson is allowed by default and tells nobody', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.report(7);
  assert.equal(f.host.api.ThirdPerson.mode, 'allowed');
  assert.deepEqual(modeOrders(f), []);
});

test('ThirdPerson.setMode tells every ready player once per change', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.report(7);
  f.report(8);
  f.report(9, { ready: false });
  const camera = f.host.api.ThirdPerson;
  camera.setMode('forced');
  camera.setMode('forced');
  assert.equal(camera.mode, 'forced');
  camera.setMode('disabled');
  camera.setMode('allowed');
  assert.equal(camera.mode, 'allowed');
  assert.deepEqual(modeOrders(f), [
    { op: 'thirdPerson', id: 7, mode: 2 },
    { op: 'thirdPerson', id: 8, mode: 2 },
    { op: 'thirdPerson', id: 7, mode: 1 },
    { op: 'thirdPerson', id: 8, mode: 1 },
    { op: 'thirdPerson', id: 7, mode: 0 },
    { op: 'thirdPerson', id: 8, mode: 0 },
  ]);
});

test('A player whose world gets ready hears the mode only while it is not allowed', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.host.api.ThirdPerson.setMode('disabled');
  f.report(7, { ready: false });
  f.report(7);
  f.host.api.ThirdPerson.setMode('allowed');
  f.report(8);
  assert.deepEqual(modeOrders(f), [
    { op: 'thirdPerson', id: 7, mode: 1 },
    { op: 'thirdPerson', id: 7, mode: 0 },
  ]);
});

test('ThirdPerson.setMode takes only allowed, disabled or forced', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  const camera = f.host.api.ThirdPerson;
  assert.throws(() => camera.setMode('on'), TypeError);
  assert.throws(() => camera.setMode(true), TypeError);
  assert.throws(() => camera.setMode(2), TypeError);
  assert.throws(() => camera.setMode(), TypeError);
  assert.throws(() => camera.setMode('toString'), TypeError);
  assert.equal(camera.mode, 'allowed');
});

test('ThirdPerson.setLimits is for every player, player.setThirdPersonLimits over it', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.report(7);
  f.report(8);
  const camera = f.host.api.ThirdPerson;
  const [bard, guard] = [7, 8].map((id) => f.host.players.get(id));
  assert.deepEqual(camera.limits, { maxDistance: 4, wheel: 'full', freeMovement: 'peace' });

  bard.setThirdPersonLimits({ maxDistance: 10 });
  assert.deepEqual(bard.thirdPersonLimits, {
    maxDistance: 10,
    wheel: 'full',
    freeMovement: 'peace',
  });
  camera.setLimits({ maxDistance: 3, wheel: 'distance' });
  // Their own distance stays, the wheel they were given no word on is the server's.
  assert.deepEqual(bard.thirdPersonLimits, {
    maxDistance: 10,
    wheel: 'distance',
    freeMovement: 'peace',
  });
  assert.deepEqual(guard.thirdPersonLimits, {
    maxDistance: 3,
    wheel: 'distance',
    freeMovement: 'peace',
  });
  bard.setThirdPersonLimits(null);
  bard.setThirdPersonLimits(null);
  assert.deepEqual(bard.thirdPersonLimits, camera.limits);
  camera.setLimits({});
  assert.deepEqual(limitOrders(f), [
    { id: 7, wheel: 2, farthest: 10 },
    { id: 7, wheel: 1, farthest: 10 },
    { id: 8, wheel: 1, farthest: 3 },
    { id: 7, wheel: 1, farthest: 3 },
    { id: 7, wheel: 2, farthest: 4 },
    { id: 8, wheel: 2, farthest: 4 },
  ]);
});

test('A player whose world gets ready hears the limits that are not the default', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.report(7, { ready: false });
  f.report(8, { ready: false });
  f.host.players.get(7).setThirdPersonLimits({ wheel: 'off' });
  assert.deepEqual(limitOrders(f), []);
  f.report(7);
  f.report(8);
  assert.deepEqual(limitOrders(f), [{ id: 7, wheel: 0, farthest: 4 }]);
});

test('The third-person limits are checked', async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.report(7);
  const camera = f.host.api.ThirdPerson;
  const player = f.host.players.get(7);
  for (const set of [camera.setLimits, (limits) => player.setThirdPersonLimits(limits)]) {
    assert.throws(() => set(), TypeError);
    assert.throws(() => set(5), TypeError);
    assert.throws(() => set({ maxDistance: '5' }), TypeError);
    assert.throws(() => set({ maxDistance: 0.5 }), RangeError);
    assert.throws(() => set({ maxDistance: 13 }), RangeError);
    assert.throws(() => set({ maxDistance: NaN }), RangeError);
    assert.throws(() => set({ wheel: 'on' }), TypeError);
    assert.throws(() => set({ wheel: 'toString' }), TypeError);
    assert.throws(() => set({ freeMovement: true }), TypeError);
    assert.throws(() => set({ freeMovement: 'toString' }), TypeError);
  }
  assert.throws(() => camera.setLimits(null), TypeError);
  assert.deepEqual(limitOrders(f), []);
});

test("Free movement is the server's to allow, for everyone and for one player", async (t) => {
  const f = serverFixture(t);
  await f.host.startAll();
  f.report(7);
  f.report(8);
  f.host.api.ThirdPerson.setLimits({ freeMovement: 'off' });
  f.host.players.get(8).setThirdPersonLimits({ freeMovement: 'always' });
  const told = f.sent
    .filter((message) => message.op === 'thirdPerson')
    .map(({ id, freeMovement }) => ({ id, freeMovement }));
  assert.deepEqual(told, [
    { id: 7, freeMovement: 0 },
    { id: 8, freeMovement: 0 },
    { id: 8, freeMovement: 2 },
  ]);
});
