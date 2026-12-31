'use strict';

// Player.setModelShape: what goes to the clients in the field "modelShapes".

const assert = require('node:assert/strict');
const test = require('node:test');

const { fieldOf, limitsOf, shapesOf, withLayer } = require('./appearance/model_shapes.cjs');

const file = 'objects/kcds/bodies/smith.json';
const none = new Map();

// Backend/integration/tests/model_shapes_test.cpp reads this field.
test('layers are written as every client reads them', () => {
  const body = withLayer(none, 'body', {
    file: 'objects/kcds/bodies/Smith.json',
    parts: { arms: 0.75, legs: 0 },
    duration: 4,
  });
  const both = withLayer(body, 'coat', {
    file: 'objects/kcds/bodies/coat.json',
    models: ['Coat01_m_torso.skin', 'coat01_m_arms.skin'],
    parts: { wide: 1 },
  });
  assert.equal(
    fieldOf(both),
    '100;body|4000|objects/kcds/bodies/smith.json||arms=750;' +
      'coat|2000|objects/kcds/bodies/coat.json|coat01_m_torso.skin,coat01_m_arms.skin|wide=1000',
  );
});

test('a layer is replaced and taken away without the others', () => {
  const two = withLayer(withLayer(none, 'a', { file, parts: { x: 1 } }), 'b', { file, parts: {} });
  assert.equal(fieldOf(withLayer(two, 'a', null)), `100;b|2000|${file}|`);
  assert.equal(
    fieldOf(withLayer(two, 'a', { file, parts: { x: 0.5 } })),
    `100;a|2000|${file}||x=500;b|2000|${file}|`,
  );
  assert.equal(fieldOf(withLayer(none, 'a', null)), '');
  // A file that only places vertices has no parts.
  assert.equal(fieldOf(withLayer(none, 'a', { file })), `100;a|2000|${file}|`);
  // The layers given stay as they were.
  assert.equal(two.size, 2);
});

test('layers read back give the same layers in the same order', () => {
  const coat = { file, parts: { wide: 0.5 }, models: ['a.skin', 'b.skin'], duration: 0.25 };
  const layers = withLayer(withLayer(none, 'coat', coat), '2', { file });
  const read = shapesOf(layers);
  assert.deepEqual(read, [
    { layer: 'coat', ...coat },
    { layer: '2', file, parts: {}, duration: 2 },
  ]);
  let again = none;
  for (const { layer, ...shape } of read) {
    again = withLayer(again, layer, shape);
  }
  assert.equal(fieldOf(again), fieldOf(layers));
  // What a script does to them changes nothing here.
  read[0].parts.wide = 1;
  assert.deepEqual(shapesOf(layers)[0].parts, coat.parts);
  assert.deepEqual(shapesOf(none), []);
});

test('shapes no client could show are refused', () => {
  for (const options of [
    3,
    { parts: {} },
    { file, parts: 1 },
    { file, parts: [1] },
    { file, parts: { Arms: 1 } },
    { file, parts: { arms: 2 } },
    { file, parts: { arms: NaN } },
    { file, parts: Object.fromEntries([...'abcdefghi'].map((name) => [name, 1])) },
    { file, parts: {}, duration: 61 },
    { file, parts: {}, models: [] },
    { file, parts: {}, models: ['objects/a.skin'] },
    { file, parts: {}, models: ['a.cgf'] },
    { file: 'objects/characters/smith.json', parts: {} },
    { file: 'objects/kcds/../smith.json', parts: {} },
    { file: 'objects/kcds/smith.json', parts: {} },
    { file: 'objects/kcds/bodies/.json', parts: {} },
    { file: 'objects/kcds/bodies//smith.json', parts: {} },
    { file, parts: {}, models: new Array(1) },
  ]) {
    assert.throws(() => withLayer(none, 'body', options), TypeError);
  }
  assert.throws(() => withLayer(none, 'Body', { file, parts: {} }), TypeError);
  let layers = none;
  for (const name of 'abcdefgh') {
    layers = withLayer(layers, name, { file, parts: {} });
  }
  assert.throws(() => withLayer(layers, 'i', { file, parts: {} }), RangeError);
});

test('the server says how much longer or shorter a bone may get', () => {
  const layers = withLayer(none, 'a', { file });
  assert.equal(fieldOf(layers, limitsOf({ length: 0.25 })), `250;a|2000|${file}|`);
  assert.equal(fieldOf(layers, limitsOf({ length: 0 })), `0;a|2000|${file}|`);
  assert.equal(fieldOf(none, limitsOf({ length: 0.25 })), '');
  // Clients read thousandths, and it is never more than was asked for.
  assert.deepEqual(limitsOf({ length: 0.2996 }), { length: 0.299 });
  assert.deepEqual(limitsOf({ length: 0.29 }), { length: 0.29 });
  for (const usual of [null, undefined, {}]) {
    assert.deepEqual(limitsOf(usual), { length: 0.1 });
  }
  for (const wrong of [0.2, 'far', { length: -0.1 }, { length: 0.51 }, { length: NaN }]) {
    assert.throws(() => limitsOf(wrong), TypeError);
  }
});
