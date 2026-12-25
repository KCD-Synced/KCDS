'use strict';

// playerDamage: health a player's own game took off them.
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { ResourceHost } = require('./host.cjs');

test('a damage report raises playerDamage with the attacker, part and reason', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-damage-'));
  const output = [];
  const host = new ResourceHost(root, { send: (e) => output.push(e), log: () => {} });
  const dir = path.join(root, 'referee');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(
    path.join(dir, 'package.json'),
    JSON.stringify({ name: 'referee', kcds: { serverScripts: ['index.js'] } }),
  );
  fs.writeFileSync(
    path.join(dir, 'index.js'),
    `kcds.core.Events.on('playerDamage', (p, by, amount, part, reason) =>
      kcds.core.Chat.sendToAll([p.id, by ? by.id : 'none', amount, part, reason].join(' ')));
    kcds.core.Events.on('playerAttack', (p, other) => kcds.core.Chat.sendToAll('attack ' + p.id + ' ' + other.id));
    kcds.core.Events.on('playerCombatCancelled', (a, b) => kcds.core.Chat.sendToAll('cancelled ' + a.id + ' ' + b.id));`,
  );
  await host.startAll();
  for (const id of [7, 8]) {
    host.updatePlayer({
      id,
      ready: true,
      position: { x: 0, y: 0, z: 0 },
      rotation: { w: 1, x: 0, y: 0, z: 0 },
    });
  }
  assert.equal(
    host.playerDamage({ id: 7, attacker: 8, amount: 12.5, reason: 1, subpart: 24 }),
    true,
  );
  assert.equal(host.playerDamage({ id: 7, attacker: 0, amount: 10, reason: 5, subpart: -1 }), true);
  assert.equal(
    host.playerDamage({ id: 7, attacker: 999, amount: 3, reason: 7, subpart: 55 }),
    true,
  );
  assert.equal(host.playerDamage({ id: 7, attacker: 0, amount: 0, reason: 7, subpart: -1 }), false);
  assert.equal(
    host.playerDamage({ id: 42, attacker: 0, amount: 1, reason: 7, subpart: -1 }),
    false,
  );
  assert.equal(host.playerAttack({ id: 8, opponent: 7 }), true);
  assert.equal(host.playerAttack({ id: 8, opponent: 99 }), false);
  const [p7, p8] = [7, 8].map((id) => host.players.get(id));
  assert.equal(p7.stopFight(p8), true);
  assert.equal(p7.stopFight(p7), false);
  assert.deepEqual(
    output.filter((e) => e.op === 'combatCancel').map((e) => [e.id, e.opponent]),
    [
      [7, 8],
      [8, 7],
    ],
  );
  assert.deepEqual(
    output.filter((e) => e.op === 'chat').map((e) => e.text),
    [
      '7 8 12.5 head combat',
      '7 none 10  scripted',
      '7 none 3 rightLeg fall',
      'attack 8 7',
      'cancelled 7 8',
    ],
  );
});

// who a player fights, and makePeace ending every fight.
test('player.opponents remembers swings either way and makePeace ends those fights', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-peace-'));
  const output = [];
  const host = new ResourceHost(root, { send: (e) => output.push(e), log: () => {} });
  await host.startAll();
  for (const id of [7, 8, 9]) {
    host.updatePlayer({
      id,
      ready: true,
      position: { x: 0, y: 0, z: 0 },
      rotation: { w: 1, x: 0, y: 0, z: 0 },
    });
  }
  const [p7, p8, p9] = [7, 8, 9].map((id) => host.players.get(id));
  host.playerAttack({ id: 8, opponent: 7 });
  host.playerAttack({ id: 7, opponent: 9 });
  assert.deepEqual(p7.opponents.map((p) => p.id).sort(), [8, 9]);
  assert.deepEqual(p8.opponents, [p7]);
  assert.equal(p7.makePeace(), 2);
  assert.deepEqual(p7.opponents, []);
  assert.deepEqual(p9.opponents, []);
  assert.equal(output.filter((e) => e.op === 'combatCancel').length, 4);
  assert.equal(p8.makePeace(), 0);
});

test('startFight locks both players on each other until stopFight, a knock-out or a disconnect', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-fights-'));
  const output = [];
  const host = new ResourceHost(root, { send: (e) => output.push(e), log: () => {} });
  const dir = path.join(root, 'duels');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(
    path.join(dir, 'package.json'),
    JSON.stringify({ name: 'duels', kcds: { serverScripts: ['index.js'] } }),
  );
  fs.writeFileSync(
    path.join(dir, 'index.js'),
    `kcds.core.Events.on('playerFightStarted', (a, b) => kcds.core.Chat.sendToAll('started ' + a.id + ' ' + b.id));
    kcds.core.Events.on('playerFightEnded', (a, b, reason) =>
      kcds.core.Chat.sendToAll('ended ' + a.id + ' ' + b.id + ' ' + reason));`,
  );
  await host.startAll();
  const at = { 7: { x: 0, y: 0, z: 0 }, 8: { x: 3, y: 0, z: 0 }, 9: { x: 40, y: 0, z: 0 } };
  for (const id of [7, 8, 9]) {
    host.updatePlayer({ id, ready: true, position: at[id], rotation: { w: 1, x: 0, y: 0, z: 0 } });
  }
  const [p7, p8, p9] = [7, 8, 9].map((id) => host.players.get(id));
  const chat = () => output.filter((e) => e.op === 'chat').map((e) => e.text);
  // The same player, one too far away: no fight.
  assert.equal(p7.startFight(p7), false);
  assert.equal(p7.startFight(p9), false);
  assert.equal(p7.startFight(p8), true);
  assert.equal(p8.startFight(p7), false, 'the pair fights already');
  assert.deepEqual(
    output.filter((e) => e.op === 'combatStart').map((e) => [e.id, e.opponent]),
    [
      [7, 8],
      [8, 7],
    ],
  );
  assert.deepEqual(p7.fights, [p8]);
  assert.deepEqual(p8.fights, [p7]);
  // stopFight ends it.
  assert.equal(p8.stopFight(p7), true);
  assert.deepEqual(p7.fights, []);
  // A knock-out ends the next one, and a knocked-out player cannot fight.
  assert.equal(p7.startFight(p8), true);
  host.playerDied(8);
  assert.equal(p7.startFight(p8), false);
  p8.revive();
  // A disconnect ends the last one.
  assert.equal(p8.startFight(p7), true);
  host.disconnect(8);
  assert.deepEqual(chat(), [
    'started 7 8',
    'ended 7 8 stopped',
    'started 7 8',
    'ended 7 8 knockedOut',
    'started 8 7',
    'ended 8 7 left',
  ]);
  assert.deepEqual(p7.fights, []);
});

test('canReach checks a target a client chose: same dimension, within range, the player up', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-reach-'));
  const host = new ResourceHost(root, { send: () => {}, log: () => {} });
  await host.startAll();
  const at = { 7: { x: 0, y: 0, z: 0 }, 8: { x: 3, y: 0, z: 0 }, 9: { x: 10, y: 0, z: 0 } };
  for (const id of [7, 8, 9]) {
    host.updatePlayer({ id, ready: true, position: at[id], rotation: { w: 1, x: 0, y: 0, z: 0 } });
  }
  const [p7, p8, p9] = [7, 8, 9].map((id) => host.players.get(id));
  assert.equal(p7.canReach(p8), true);
  assert.equal(p7.canReach(p9), false);
  assert.equal(p7.canReach(p9, 12), true);
  assert.equal(p7.canReach({ x: 0, y: 3, z: 0 }), true);
  assert.equal(p7.canReach({ x: 0, y: 3.6, z: 0 }), false);
  assert.throws(() => p7.canReach(p8, 0), TypeError);
  assert.throws(() => p7.canReach(p8, 101), RangeError);
  assert.throws(() => p7.canReach('p8'), TypeError);
  assert.throws(() => p7.canReach({ x: 'a', y: 0, z: 0 }), TypeError);
  // A player down, or a target who left, is out of reach.
  host.playerDied(7);
  assert.equal(p7.canReach(p8), false);
  p7.revive();
  host.disconnect(8);
  assert.equal(p7.canReach(p8), false);
  fs.rmSync(root, { recursive: true, force: true });
});

test('playerHarm rules on harm that is not another player blow: refuse it or set its damage', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-harm-'));
  const output = [];
  const host = new ResourceHost(root, { send: (e) => output.push(e), log: () => {} });
  const dir = path.join(root, 'safety');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(
    path.join(dir, 'package.json'),
    JSON.stringify({ name: 'safety', kcds: { serverScripts: ['index.js'] } }),
  );
  fs.writeFileSync(
    path.join(dir, 'index.js'),
    `kcds.core.Events.on('playerHarm', (player, harm) => {
      kcds.core.Chat.sendToAll([harm.reason, harm.damage, harm.bodyPart, harm.attacker ? 'npc' : 'none'].join(' '));
      if (harm.reason === 'fall') return false;
      if (harm.reason === 'collision') harm.damage = 0;
      if (harm.attacker) harm.damage = harm.damage / 2;
    });`,
  );
  // Without a playerHarm handler nothing waits; with one, other harm does.
  host.pumpHitRules();
  await host.startAll();
  host.pumpHitRules();
  assert.deepEqual(
    output.filter((e) => e.op === 'hitRules').map((e) => ({ ...e })),
    [
      { op: 'hitRules', enabled: false, harm: false },
      { op: 'hitRules', enabled: false, harm: true },
    ],
  );
  host.updatePlayer({
    id: 7,
    ready: true,
    position: { x: 0, y: 0, z: 0 },
    rotation: { w: 1, x: 0, y: 0, z: 0 },
  });
  const npc = host.npcs.Npc.create({ position: { x: 1, y: 0, z: 0 } });
  host.playerHarm({ id: 7, request: 1, amount: 30, reason: 7, subpart: 55, attacker: 0 });
  host.playerHarm({ id: 7, request: 2, amount: 12, reason: 1, subpart: 23, attacker: npc.id });
  host.playerHarm({ id: 7, request: 3, amount: 5, reason: 4, subpart: -1, attacker: 0 });
  host.playerHarm({ id: 7, request: 4, amount: 8, reason: 2, subpart: -1, attacker: 0 });
  assert.equal(host.playerHarm({ id: 99, request: 5, amount: 8, reason: 2, subpart: -1 }), false);
  assert.deepEqual(
    output.filter((e) => e.op === 'chat').map((e) => e.text),
    ['fall 30 rightLeg none', 'combat 12 head npc', 'collision 5  none', 'gunshot 8  none'],
  );
  assert.deepEqual(
    output
      .filter((e) => e.op === 'hitVerdict')
      .map(({ request, ruling, value }) => [request, ruling, value]),
    [
      [1, 0, 0],
      [2, 2, 6],
      [3, 0, 0],
      [4, 1, 0],
    ],
  );
  fs.rmSync(root, { recursive: true, force: true });
});

test('a collision with a horse names the horse and its rider in playerHarm and playerDamage', async () => {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'kcds-collision-'));
  const output = [];
  const host = new ResourceHost(root, {
    entityIds: { first: 500, count: 1025 },
    send: (e) => output.push(e),
    log: () => {},
  });
  const dir = path.join(root, 'trample');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(
    path.join(dir, 'package.json'),
    JSON.stringify({ name: 'trample', kcds: { serverScripts: ['index.js'] } }),
  );
  fs.writeFileSync(
    path.join(dir, 'index.js'),
    `kcds.core.Events.on('playerHarm', (player, harm) => {
      kcds.core.Chat.sendToAll(['harm', harm.reason, harm.horse ? harm.horse.id : 'none',
        harm.rider ? harm.rider.id : 'none', harm.attacker ? 'npc' : 'none'].join(' '));
      if (harm.horse) harm.damage = harm.damage / 5;
    });
    kcds.core.Events.on('playerDamage', (p, by, amount, part, reason, horse) =>
      kcds.core.Chat.sendToAll(['damage', reason, by ? by.id : 'none', horse ? horse.id : 'none', amount].join(' ')));`,
  );
  await host.startAll();
  for (const id of [7, 8]) {
    host.updatePlayer({
      id,
      ready: true,
      position: { x: 0, y: 0, z: 0 },
      rotation: { w: 1, x: 0, y: 0, z: 0 },
    });
  }
  const ridden = host.api.Horse.spawn({ x: 1, y: 0, z: 0 });
  const led = host.api.Horse.spawn({ x: 2, y: 0, z: 0 });
  ridden.riderId = 8;
  host.playerHarm({ id: 7, request: 1, amount: 25, reason: 4, subpart: -1, attacker: ridden.id });
  host.playerHarm({ id: 7, request: 2, amount: 25, reason: 4, subpart: -1, attacker: led.id });
  host.playerHarm({ id: 7, request: 3, amount: 25, reason: 4, subpart: -1, attacker: 0 });
  // A horse's id names a horse only for a collision.
  host.playerHarm({ id: 7, request: 4, amount: 10, reason: 7, subpart: -1, attacker: led.id });
  host.playerDamage({ id: 7, attacker: ridden.id, amount: 5, reason: 4, subpart: -1 });
  host.playerDamage({ id: 7, attacker: led.id, amount: 5, reason: 4, subpart: -1 });
  host.playerDamage({ id: 7, attacker: 8, amount: 5, reason: 1, subpart: -1 });
  assert.deepEqual(
    output.filter((e) => e.op === 'chat').map((e) => e.text),
    [
      `harm collision ${ridden.id} 8 none`,
      `harm collision ${led.id} none none`,
      'harm collision none none none',
      'harm fall none none none',
      `damage collision 8 ${ridden.id} 5`,
      `damage collision none ${led.id} 5`,
      'damage combat 8 none 5',
    ],
  );
  assert.deepEqual(
    output
      .filter((e) => e.op === 'hitVerdict')
      .map(({ request, ruling, value }) => [request, ruling, value]),
    [
      [1, 2, 5],
      [2, 2, 5],
      [3, 1, 0],
      [4, 1, 0],
    ],
  );
  fs.rmSync(root, { recursive: true, force: true });
});
