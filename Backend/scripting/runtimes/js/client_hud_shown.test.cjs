'use strict';

// Hud.isShown and nativeHudShown (Client/resources/hud.cjs): whether the game draws a part of its
// HUD, as the game client tells each change ({ op: 'hudShown', part, shown }), read without a
// request to the game.
const test = require('node:test');
const assert = require('node:assert/strict');
const { ResourceHud } = require('../../../../Client/resources/hud.cjs');

function setup() {
  const sent = [];
  const emitted = [];
  const asked = [];
  const hud = new ResourceHud({
    send: (message) => sent.push(message),
    emit: (name, args) => emitted.push([name, ...args]),
    ask: (request) => {
      asked.push(request);
      return null;
    },
  });
  return { hud, sent, emitted, asked, facade: hud.facade('needs') };
}

test('nothing is shown before the game client told', () => {
  const { facade } = setup();
  assert.equal(facade.isShown('hud'), false);
  assert.equal(facade.isShown('vitals'), false);
  assert.equal(facade.isShown('compass'), false);
});

test('a change is raised once and read back without asking the game', () => {
  const { hud, facade, emitted, asked, sent } = setup();
  hud.receiveShown({ part: 'vitals', shown: true });
  hud.receiveShown({ part: 'vitals', shown: true });
  assert.equal(facade.isShown('vitals'), true);
  hud.receiveShown({ part: 'vitals', shown: false });
  assert.equal(facade.isShown('vitals'), false);
  assert.deepEqual(emitted, [
    ['nativeHudShown', 'vitals', true],
    ['nativeHudShown', 'vitals', false],
  ]);
  assert.deepEqual(asked, []);
  assert.deepEqual(sent, []);
});

test('the photo mode is told like a part', () => {
  const { hud, facade, emitted } = setup();
  assert.equal(facade.isShown('photoMode'), false);
  hud.receiveShown({ part: 'photoMode', shown: true });
  assert.equal(facade.isShown('photoMode'), true);
  hud.receiveShown({ part: 'photoMode', shown: false });
  assert.deepEqual(emitted, [
    ['nativeHudShown', 'photoMode', true],
    ['nativeHudShown', 'photoMode', false],
  ]);
});

test('a part reported hidden that was never shown raises nothing', () => {
  const { hud, emitted } = setup();
  hud.receiveShown({ part: 'compass', shown: false });
  assert.deepEqual(emitted, []);
});

test('unknown parts and broken reports are ignored', () => {
  const { hud, emitted } = setup();
  hud.receiveShown({ part: 'Stats', shown: true });
  hud.receiveShown({ part: 'vitals', shown: 1 });
  hud.receiveShown({});
  assert.deepEqual(emitted, []);
});

test('isShown names its parts', () => {
  const { facade } = setup();
  assert.throws(() => facade.isShown('Compass'), TypeError);
  assert.throws(() => facade.isShown('toString'), TypeError);
  assert.throws(() => facade.isShown(), TypeError);
});
