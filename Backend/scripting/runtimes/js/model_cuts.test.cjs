'use strict';

// Player.cutModel, continueCut, setModelPiece, modelCuts and mendModels: what goes to the clients in
// the field "modelCuts".

const assert = require('node:assert/strict');
const test = require('node:test');

const { serverFixture } = require('../../../../Dev/testkit/guide_scenarios/fixtures.cjs');
const {
  LIMITS,
  limitsOf,
  cutOf,
  fieldOf,
  stepsOf,
  pieceOf,
  withCut,
  withCutLedOn,
  withPiece,
} = require('./appearance/model_cuts.cjs');

const pointsAt = (...points) => points.map(([x, y]) => ({ x, y }));
const CUT = {
  model: 'coat01_torso.skin',
  origin: { x: 0, y: 0.15, z: 1.2 },
  points: pointsAt([-0.1, 0], [0, 0.0055], [0.1, 0]),
};

test('cuts are written as every client reads them', () => {
  const closed = {
    ...CUT,
    closed: true,
    duration: 0,
    points: pointsAt([0, 0], [0.05, 0], [0, 0.05]),
  };
  const cuts = withCut(withCut([], 1, cutOf(CUT)), 3, cutOf(closed));
  // Backend/integration/tests/model_cuts_test.cpp reads this field.
  assert.equal(
    fieldOf(cuts),
    '1|coat01_torso.skin|0|3000|60|0,150,1200|-10000,0,0|0,0,10000|-1000,0 0,55 1000,0;' +
      '3|coat01_torso.skin|1|0|60|0,150,1200|-10000,0,0|0,0,10000|0,0 500,0 0,500',
  );
  assert.equal(fieldOf([]), '');
});

test('only what a script tunes is sent', () => {
  const tuned = { ...CUT, look: { gape: 0.03, lag: 0.12 }, piece: { weight: 0.4, stays: 30 } };
  // Backend/integration/tests/model_cuts_test.cpp reads this part.
  const plain = fieldOf([{ id: 1, ...cutOf(CUT) }]);
  assert.equal(
    fieldOf([{ id: 1, ...cutOf(tuned) }]),
    `${plain}|gape=300,lag=1200,weight=4000,stays=300000`,
  );
  const empty = { ...CUT, look: {}, piece: { weight: undefined } };
  assert.equal(fieldOf([{ id: 1, ...cutOf(empty) }]), plain);
});

test('a cut no client could make is refused', () => {
  const bad = [
    null,
    { ...CUT, model: '../coat.skin' },
    { ...CUT, model: 'coat.cgf' },
    { ...CUT, points: [{ x: 0, y: 0 }] },
    {
      ...CUT,
      points: pointsAt([0, 0], [NaN, 0]),
    },
    { ...CUT, closed: true, points: CUT.points.slice(0, 2) },
    { ...CUT, origin: undefined },
    { ...CUT, right: { x: 0, y: 0, z: 1 } },
    { ...CUT, depth: 0 },
    { ...CUT, duration: 61 },
    { ...CUT, look: null },
    { ...CUT, look: { gape: 1 } },
    { ...CUT, look: { weight: 1 } },
    { ...CUT, piece: { weight: '1' } },
    { ...CUT, upTo: -0.1 },
  ];
  for (const options of bad) {
    assert.throws(() => cutOf(options), TypeError);
  }
});

function circle(count) {
  return Array.from({ length: count }, (_, index) => {
    const angle = (2 * Math.PI * index) / count;
    return { x: 0.1 * Math.cos(angle), y: 0.1 * Math.sin(angle) };
  });
}

test('a player has a limited number of cuts', () => {
  let cuts = [];
  for (let id = 1; id <= LIMITS.cuts; ++id) {
    cuts = withCut(cuts, id, cutOf(CUT));
  }
  assert.throws(() => withCut(cuts, 99, cutOf(CUT)), RangeError);
  assert.equal(withCut(cuts, 99, cutOf(CUT), limitsOf({ cuts: 13 })).length, 13);
  assert.throws(() => withCut([], 1, cutOf(CUT), limitsOf({ cuts: 0 })), RangeError);
});

test('a server sets its own limits, up to what a client takes', () => {
  assert.equal(limitsOf(null), LIMITS);
  assert.equal(limitsOf(undefined), LIMITS);
  assert.deepEqual(limitsOf({ points: 200 }), { cuts: 12, points: 200, size: 4000 });
  for (const wrong of [1, { cuts: 1.5 }, { cuts: 257 }, { points: 3 }, { size: '9' }]) {
    assert.throws(() => limitsOf(wrong), TypeError);
  }
  const long = { ...CUT, points: circle(200), closed: true };
  assert.throws(() => cutOf(long), TypeError);
  assert.equal(cutOf(long, limitsOf({ points: 201 })).points.length, 200);
});

const LED = {
  ...CUT,
  points: pointsAt([0, 0], [0.3, 0]),
  upTo: 0.1,
  duration: 5,
};

// The time of a cut that goes to its end, or the step of one that waits.
function timeOf(cut) {
  return stepsOf([cut]) || fieldOf([cut]).split('|')[3];
}

test('a cut waits on its way and is led on', () => {
  let cuts = withCut([], 1, cutOf(LED));
  assert.equal(timeOf(cuts[0]), '1,5000,1000');
  cuts = withCutLedOn(cuts, 1, { upTo: 0.2, duration: 2 });
  assert.equal(timeOf(cuts[0]), '1,2000,2000');

  // Only the step is sent again, not the line.
  assert.equal(fieldOf(cuts), fieldOf(withCut([], 1, cutOf(LED))));

  // Another way from where the blades stand.
  cuts = withCutLedOn(cuts, 1, { points: [{ x: 0.2, y: 0.1 }], upTo: 0.25 });
  assert.deepEqual(cuts[0].points, pointsAt([0, 0], [0.2, 0], [0.2, 0.1]));
  // Back again, as someone sews it up.
  cuts = withCutLedOn(cuts, 1, { upTo: 0.1, duration: 1 });
  assert.equal(timeOf(cuts[0]), '1,1000,1000');

  // Without upTo it goes to the end and no longer waits.
  cuts = withCutLedOn(cuts, 1, {});
  assert.equal(timeOf(cuts[0]), '3000');
  assert.throws(() => withCutLedOn(cuts, 1, {}), RangeError);
  assert.throws(() => withCutLedOn(cuts, 2, {}), RangeError);
});

test('a script says which part of an open line falls', () => {
  const side = (cut) => fieldOf([{ ...cut, id: 1 }]).split('|')[2];
  assert.equal(side(cutOf(CUT)), '0');
  assert.equal(side(cutOf({ ...CUT, falls: 'left' })), '2');
  assert.equal(side(cutOf({ ...CUT, falls: 'smaller' })), '3');
  assert.throws(() => cutOf({ ...CUT, falls: 'up' }), TypeError);
  // Known only once the blades have come round.
  const cuts = withCut([], 1, cutOf(LED));
  const points = [{ x: 0.1, y: 0.3 }];
  assert.equal(side(withCutLedOn(cuts, 1, { points, falls: 'smaller' })[0]), '3');
  assert.equal(side(withCutLedOn(cuts, 1, { points: [], falls: 'left' })[0]), '2');
  const kept = withCutLedOn(cuts, 1, { upTo: 0.2, falls: 'left' });
  assert.equal(side(withCutLedOn(kept, 1, {})[0]), '2');
});

test('points that lead nowhere are left out', () => {
  const points = pointsAt([0, 0], [0.1, 0], [0.1, 0.3], [0.2, 0.3]);
  const doubled = points.flatMap((point) => [point, { ...point }]);
  assert.deepEqual(cutOf({ ...LED, points: doubled }).points, points);
  // Sent another way exactly at a corner.
  const four = limitsOf({ points: 4 });
  const cuts = withCut([], 1, cutOf({ ...LED, points, upTo: 0.4 }, four));
  const [turned] = withCutLedOn(cuts, 1, { points: [{ x: 0, y: 0.3 }] }, four);
  assert.deepEqual(turned.points, [...points.slice(0, 3), { x: 0, y: 0.3 }]);
});

test('a cut can be ended also when the field is full', () => {
  const points = pointsAt([-0.3, -0.3], [-0.1, -0.3], [-0.1, -0.1]);
  const line = { ...LED, points, closed: true, upTo: 0.5, duration: 0 };
  const waiting = [{ ...cutOf(line), id: 2 ** 31 }];
  const size = fieldOf(waiting).length + stepsOf(waiting).length;
  const cuts = withCut([], 2 ** 31, cutOf(line), limitsOf({ size }));
  const full = limitsOf({ size });
  assert.doesNotThrow(() => withCutLedOn(cuts, 2 ** 31, { points: [], duration: 60 }, full));
});

test('a full field has room for every cut to end and every piece to be taken', () => {
  const limits = limitsOf({ cuts: 256, points: 512, size: 32000 });
  const points = (count) =>
    Array.from({ length: count }, (_, x) => ({ x: x % 2 ? 2.9999 : -2.9999, y: -2.9999 }));
  let cuts = [];
  const add = (count) => {
    const line = { ...LED, points: points(count), upTo: 6.1234, model: `m${cuts.length}.skin` };
    // The longest ids there are.
    cuts = withCut(cuts, 0x7fffff00 + cuts.length, cutOf(line, limits), limits);
  };
  while (cuts.length < 255) {
    add(3);
  }
  // The longest line that still fits.
  for (let count = 512; cuts.length === 255; --count) {
    try {
      add(count);
    } catch (error) {
      assert.ok(error instanceof RangeError);
    }
  }
  assert.ok(fieldOf(cuts).length + stepsOf(cuts).length > 31980);
  const all = cuts.map(({ id }) => id);
  for (const id of all) {
    cuts = withPiece(cuts, id, { holder: { id: 0xffffffff }, hand: 'left' });
  }
  assert.ok(fieldOf(cuts).length + stepsOf(cuts).length > 32000);
  for (const id of all) {
    const way = id % 2 ? { points: [] } : {};
    cuts = withCutLedOn(cuts, id, { ...way, duration: 59.999 }, limits);
  }
  assert.ok(fieldOf(cuts).length <= 40960);
});

test('a line all in one place only waits', () => {
  const points = pointsAt([0.1, 0], [0.1, 0]);
  assert.throws(() => cutOf({ ...CUT, points }), TypeError);
  const cuts = withCut([], 1, cutOf({ ...CUT, points, upTo: 0 }));
  assert.throws(() => withCutLedOn(cuts, 1, {}), TypeError);
  assert.equal(withCutLedOn(cuts, 1, { points: [{ x: 0.2, y: 0 }] })[0].points.length, 2);
});

test('a waiting cut can end where it stands', () => {
  const [cut] = withCutLedOn(withCut([], 1, cutOf(LED)), 1, { points: [] });
  assert.deepEqual(cut.points, pointsAt([0, 0], [0.1, 0]));
  assert.equal(cut.upTo, undefined);
  const untouched = withCut([], 1, cutOf({ ...LED, upTo: 0 }));
  assert.deepEqual(withCutLedOn(untouched, 1, { points: [] }), []);

  // One led all the way round stays a closed line.
  const round = { ...LED, points: [...LED.points, { x: 0.1, y: 0.2 }], closed: true, upTo: 9 };
  const [whole] = withCutLedOn(withCut([], 1, cutOf(round)), 1, { points: [] });
  assert.equal(whole.closed, true);
  assert.deepEqual(whole.points, round.points);

  // The end takes the time it is given, also none.
  const waiting = withCut([], 1, cutOf(round));
  assert.equal(whole.duration, 0.5);
  assert.equal(withCutLedOn(waiting, 1, { points: [], duration: 0 })[0].duration, 0);
  assert.equal(withCutLedOn(waiting, 1, { points: [], duration: 10 })[0].duration, 10);
});

test('a closed line ended on its last side is one clients take', () => {
  assert.throws(() => cutOf({ ...LED, points: circle(64), closed: true }), TypeError);
  const round = cutOf({ ...LED, points: circle(63), closed: true, upTo: 0.624 });
  const [ended] = withCutLedOn(withCut([], 1, round), 1, { points: [] });
  assert.equal(ended.closed, false);
  assert.equal(ended.points.length, 64);
  assert.doesNotThrow(() => cutOf(ended));
  const start = withCut([], 1, cutOf(LED));
  assert.throws(() => withCutLedOn(start, 1, { points: circle(63), closed: true }), RangeError);
});

test('cuts that filled the field fit again under new ids', () => {
  const points = Array.from({ length: 64 }, (_, x) => ({ x: x / 64, y: 1.2345 }));
  let cuts = [];
  assert.throws(() => {
    for (;;) {
      cuts = withCut(cuts, cuts.length + 1, cutOf({ ...CUT, points }));
    }
  }, RangeError);
  assert.ok(cuts.length > 2);
  assert.doesNotThrow(() =>
    cuts.reduce((back, cut, index) => withCut(back, 1000000000 + index, cutOf(cut)), []),
  );
});

test('a line led back to its start can be closed', () => {
  const points = pointsAt([0.1, 0.1], [0, 0.1]);
  const [cut] = withCutLedOn(withCut([], 1, cutOf(LED)), 1, { points, closed: true });
  assert.equal(cut.closed, true);
  assert.equal(cut.points.length, 4);
});

test('the next cut in the piece ends one that waits', () => {
  const cuts = withCut(withCut([], 1, cutOf(LED)), 2, cutOf(CUT));
  assert.deepEqual(cuts[0].points, pointsAt([0, 0], [0.1, 0]));
  assert.equal(cuts[0].upTo, undefined);
  // One that has not begun leaves nothing, and another piece's goes on waiting.
  const untouched = withCut([], 1, cutOf({ ...LED, upTo: 0 }));
  assert.equal(withCut(untouched, 2, cutOf(CUT)).length, 1);
  const other = cutOf({ ...CUT, model: 'hose.skin' });
  assert.equal(withCut(untouched, 2, other)[0].upTo, 0);
});

test('a script keeps the cuts and gives them back', async (t) => {
  const { host, sent, report } = serverFixture(t);
  await host.startAll();
  const field = () => sent.filter((message) => message.op === 'playerModelCuts').pop().field;
  const player = report(3);
  assert.deepEqual(player.modelCuts, []);
  player.cutModel(CUT);
  const id = player.cutModel({ ...LED, model: 'hose.skin' });
  player.continueCut(id, { upTo: 0.2 });
  const before = field();

  const kept = JSON.parse(JSON.stringify(player.modelCuts));
  player.mendModels('Hose.skin');
  assert.equal(player.modelCuts.length, 1);
  player.mendModels();
  assert.equal(field(), '');
  for (const cut of kept) {
    player.cutModel({ ...cut, duration: 0 });
  }
  const times = /\|3000/g;
  assert.equal(
    field().replace(/(^|;)\d+\|/g, '$1|'),
    before.replace(times, '|0').replace(/(^|;)\d+\|/g, '$1|'),
  );
});

test('a script says who holds a piece and when it is gone', async (t) => {
  const { host, sent, report } = serverFixture(t);
  await host.startAll();
  const ending = () =>
    sent
      .filter((message) => message.op === 'playerModelCuts')
      .pop()
      .field.split('|')
      .slice(9);
  const player = report(3);
  const tailor = report(4);
  const cut = player.cutModel(CUT);
  assert.deepEqual(ending(), []);
  // Backend/integration/tests/model_cuts_test.cpp reads these endings.
  player.setModelPiece(cut, { holder: tailor, hand: 'left' });
  assert.deepEqual(ending(), ['', '4,1']);
  player.setModelPiece(cut, { holder: tailor });
  assert.deepEqual(ending(), ['', '4,0']);
  player.setModelPiece(cut, {});
  assert.deepEqual(ending(), []);
  // What a null of C# and Lua comes as.
  for (const none of [null, undefined]) {
    player.setModelPiece(cut, {});
    player.setModelPiece(cut, none);
    assert.deepEqual(ending(), ['', 'gone']);
  }

  const tuned = player.cutModel({ ...CUT, piece: { stays: 30 } });
  player.setModelPiece(tuned, null);
  assert.deepEqual(ending().slice(-2), ['stays=300000', 'gone']);
  assert.ok(player.modelCuts.every((one) => !('fate' in one)));

  assert.throws(() => player.setModelPiece(99, null), RangeError);
  for (const bad of ['x', { holder: 4 }, { holder: tailor, hand: 'both' }]) {
    assert.throws(() => player.setModelPiece(cut, bad), TypeError);
  }
});

test('new shape limits reach the players who have shapes', async (t) => {
  const { host, sent, report } = serverFixture(t);
  await host.startAll();
  const { Player } = host.api;
  const shapes = () => sent.filter((message) => message.op === 'playerModelShapes');
  const player = report(3);
  report(4);
  player.setModelShape('body', { file: 'objects/kcds/bodies/smith.json', parts: { tall: 1 } });
  assert.ok(shapes().pop().field.startsWith('100;body|'));
  const before = shapes().length;
  assert.deepEqual(Player.setShapeLimits({ length: 0.25 }), { length: 0.25 });
  assert.equal(shapes().length, before + 1);
  assert.equal(shapes().pop().id, 3);
  assert.ok(shapes().pop().field.startsWith('250;body|'));
  assert.deepEqual(Player.setShapeLimits(null), { length: 0.1 });
});

test('a game is believed only what can be true of a piece', () => {
  const wearer = { x: 10, y: 20, z: 30 };
  const told = { cut: 1, state: 'lies', position: { x: 10.5, y: 20, z: 29 }, area: 0.4 };
  const [cut] = withCut([], 1, cutOf(CUT));
  assert.deepEqual(pieceOf([cut], told, wearer), { ...told, model: CUT.model });
  const lies = [
    null,
    { ...told, cut: 2 },
    { ...told, state: 'held' },
    { ...told, state: undefined },
    { ...told, position: { x: 500, y: 20, z: 30 } },
    { ...told, position: { x: 10, y: 20 } },
    { ...told, area: 0 },
    { ...told, area: 1000 },
    { ...told, area: '1' },
  ];
  for (const report of lies) {
    assert.equal(pieceOf([cut], report, wearer), null);
  }
  assert.equal(pieceOf([{ ...cut, upTo: 0.1 }], told, wearer), null, 'still being cut');
  assert.equal(pieceOf([{ ...cut, duration: 0 }], told, wearer), null, 'nothing fell');
});

test('scripts hear where a piece is once each time it falls or is taken', async (t) => {
  const { host, report } = serverFixture(t);
  await host.startAll();
  const player = report(3);
  const heard = [];
  const emit = host.emit.bind(host);
  host.emit = (name, ...args) => {
    if (name === 'modelPieceFallen') {
      heard.push(args[1]);
    }
    return emit(name, ...args);
  };
  const cut = player.cutModel(CUT);
  const { x, y, z } = player.position;
  const told = { cut, state: 'lies', position: { x, y, z }, area: 0.4 };
  const held = { ...told, state: 'held' };
  host.modelPieceLanded(player, told);
  host.modelPieceLanded(player, told);
  host.modelPieceLanded(undefined, told);
  assert.deepEqual(heard, [{ ...told, model: CUT.model }]);

  player.setModelPiece(cut, { holder: player });
  host.modelPieceLanded(player, told);
  host.modelPieceLanded(player, held);
  player.setModelPiece(cut, {});
  host.modelPieceLanded(player, held);
  host.modelPieceLanded(player, told);
  assert.deepEqual(
    heard.map((piece) => piece.state),
    ['lies', 'held', 'lies'],
  );

  // One that was told of is not told of again when it is taken away, or when nothing changed.
  const gone = { ...told, state: 'gone' };
  player.setModelPiece(cut, {});
  host.modelPieceLanded(player, told);
  player.setModelPiece(cut, null);
  host.modelPieceLanded(player, gone);
  assert.equal(heard.length, 3);

  // Nor when somebody leaves who held another one.
  const other = player.cutModel(CUT);
  host.modelPieceLanded(player, { ...told, cut: other });
  const third = player.cutModel(CUT);
  const tailor = report(4);
  player.setModelPiece(third, { holder: tailor });
  host.disconnect(tailor.id);
  host.modelPieceLanded(player, { ...told, cut: other });
  assert.equal(heard.length, 4);
  host.modelPieceLanded(player, { ...told, cut: third });
  assert.equal(heard.length, 5);
});

test('a closed line stopped on its last side stays open', () => {
  const square = pointsAt([0, 0], [0.1, 0], [0.1, 0.1], [0, 0.1]);
  const waiting = withCut([], 1, cutOf({ ...CUT, points: square, closed: true, upTo: 0.35 }));
  const [stopped] = withCutLedOn(waiting, 1, { points: [] });
  assert.equal(stopped.closed, false);
  assert.deepEqual(stopped.points, [...square, { x: 0, y: 0.05 }]);
  const whole = withCutLedOn(waiting, 1, { upTo: 0.9 });
  assert.equal(whole[0].upTo, 0.4);
  const [round] = withCutLedOn(whole, 1, { points: [] });
  assert.equal(round.closed, true);
  assert.deepEqual(round.points, square);
});

test('a waiting cut given back in silence ends in silence', () => {
  const waiting = withCut([], 1, cutOf({ ...CUT, duration: 0, upTo: 0.1 }));
  assert.equal(withCutLedOn(waiting, 1, { points: [] })[0].duration, 0);
  const still = withCut(
    [],
    1,
    cutOf({ ...CUT, points: [CUT.points[0], CUT.points[0]], upTo: 0.1 }),
  );
  assert.deepEqual(withCutLedOn(still, 1, { points: [] }), []);
});

test('a piece falls when the player who holds it leaves', async (t) => {
  const { host, sent, report } = serverFixture(t);
  await host.startAll();
  const player = report(3);
  const tailor = report(4);
  const cut = player.cutModel(CUT);
  player.setModelPiece(cut, { holder: tailor });
  host.disconnect(tailor.id);
  const { field } = sent.filter((message) => message.op === 'playerModelCuts').pop();
  assert.ok(!field.endsWith('|4,0'));
});
