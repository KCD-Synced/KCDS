'use strict';

// Cuts in the clothes a player wears: Player.cutModel, continueCut, setModelPiece, modelCuts and
// mendModels.
//
// The server keeps them in the player's NetworkPlayer field "modelCuts"
// (kcd2s/integration/model_cuts.hpp describes it). Every client cuts the piece on that player's
// body; a player who joins later sees the cuts done.
//
// A cut with `upTo` waits there for the script to lead it on (continueCut). It is the last one of
// its piece: the next cut in the piece ends it where it stands.

// What a server allows until a script says otherwise (Player.setCutLimits), and the most a client
// takes: the cuts of one player, the points of one line and the characters of the whole field.
const LIMITS = Object.freeze({ cuts: 12, points: 64, size: 4000 });
const MOST = Object.freeze({ cuts: 256, points: 512, size: 32000 });
const MAX_REACH = 3;
const MAX_WAY = 1000;
const MAX_ID = 0x7fffffff;
// A shorter line cuts nothing (metres).
const LEAST_WAY = 0.002;
// The seconds a cut that ends where it stands still opens.
const END_SECONDS = 0.5;
// How far from the player a piece may be (metres; somebody may carry it off) and the cloth it may
// have (square metres).
const PIECE_REACH = 100;
const MOST_AREA = 20;
// What a script may tune, each { key of the field, least, most } (model_cuts.hpp has the same
// limits and the values used for what it leaves out).
const LOOK = {
  gape: ['gape', 0, 0.2],
  gapeShare: ['share', 0, 0.5],
  lift: ['lift', 0, 0.05],
  lean: ['lean', 0, 0.2],
  softness: ['soft', 0.005, 0.3],
  lag: ['lag', 0.005, 1],
};
const PIECE = {
  weight: ['weight', 0.01, 20],
  speed: ['speed', 0, 3],
  stays: ['stays', 1, 600],
};
const MODEL = /^[A-Za-z0-9_-]{1,91}\.skin$/;

function number(value, name, low, high) {
  if (typeof value !== 'number' || !(value >= low && value <= high)) {
    throw new TypeError(`Cut: ${name} is a number from ${low} to ${high}`);
  }
  return value;
}

// A length as the field holds it, in tenths of a millimetre, so what modelCuts gives back is what
// the games were sent.
function rounded(value) {
  return Math.round(value * 10000) / 10000;
}

function vector(value, name, reach) {
  if (value === null || typeof value !== 'object') {
    throw new TypeError(`Player.cutModel: ${name} is a position { x, y, z }`);
  }
  return ['x', 'y', 'z'].map((axis) => number(value[axis], `${name}.${axis}`, -reach, reach));
}

function unit(value, name) {
  const parts = vector(value, name, 1000);
  const length = Math.hypot(...parts);
  if (length < 1e-6) {
    throw new TypeError(`Player.cutModel: ${name} has no length`);
  }
  return parts.map((part) => part / length);
}

function integers(values, scale) {
  // `|| 0` turns -0 into 0.
  return values.map((value) => Math.round(value * scale) || 0).join(',');
}

// The settings a script gave, checked.
function settings(options, name, keys) {
  if (options === undefined) {
    return {};
  }
  if (options === null || typeof options !== 'object') {
    throw new TypeError(`Player.cutModel: ${name} is { ${Object.keys(keys).join(', ')} }`);
  }
  const given = Object.entries(options).filter(([, value]) => value !== undefined);
  for (const [option, value] of given) {
    if (!Object.hasOwn(keys, option)) {
      throw new TypeError(`Player.cutModel: ${name} has no ${option}`);
    }
    const [, low, high] = keys[option];
    number(value, `${name}.${option}`, low, high);
  }
  return Object.fromEntries(given);
}

// Settings as the field's last part holds them.
function tuned(options, keys) {
  return Object.entries(options).map(
    ([option, value]) => `${keys[option][0]}=${integers([value], 10000)}`,
  );
}

function pointsOf(points, least, limits) {
  if (!Array.isArray(points) || points.length < least || points.length > limits.points) {
    throw new TypeError(`Cut: points are ${least} to ${limits.points} positions { x, y } here`);
  }
  // Array.from also visits the holes of a sparse array.
  return Array.from(points, (point, index) => ({
    x: rounded(number(point?.x, `points[${index}].x`, -MAX_REACH, MAX_REACH)),
    y: rounded(number(point?.y, `points[${index}].y`, -MAX_REACH, MAX_REACH)),
  }));
}

// Without the points that lie where the one before does: they lead nowhere.
function distinct(points) {
  return points.filter(
    ({ x, y }, index) => index === 0 || x !== points[index - 1].x || y !== points[index - 1].y,
  );
}

// A closed line comes back to its first point, which counts as one more: ended on its last side it
// is an open line with that many.
function fits(points, closed, limits) {
  return points.length >= (closed ? 3 : 2) && points.length + (closed ? 1 : 0) <= limits.points;
}

// What an open line from edge to edge takes off. The first is the default.
const FALLS = ['right', 'left', 'smaller'];

function fallsOf(falls) {
  if (!FALLS.includes(falls)) {
    throw new TypeError("Cut: falls is 'right', 'left' or 'smaller'");
  }
  return falls;
}

function closedOf(closed) {
  if (typeof closed !== 'boolean') {
    throw new TypeError('Cut: closed is true or false');
  }
  return closed;
}

// The checked cut of what a script gave. Throws a TypeError for one no client could make.
function cutOf(options, limits = LIMITS) {
  if (options === null || typeof options !== 'object') {
    throw new TypeError('Player.cutModel takes { model, origin, points, ... }');
  }
  const { model, duration = 3, depth = 0.06 } = options;
  if (typeof model !== 'string' || !MODEL.test(model)) {
    throw new TypeError('Player.cutModel: model is the file name of a worn .skin');
  }
  const closed = closedOf(options.closed ?? false);
  const all = pointsOf(options.points, 0, limits);
  // One place alone is where a cut starts that is led on from there.
  const points = distinct(all).length > 1 ? distinct(all) : all;
  if (!fits(points, closed, limits)) {
    throw new TypeError(
      `Player.cutModel: a line has 2 to ${limits.points} points, a closed one 3 to ${
        limits.points - 1
      }`,
    );
  }
  // A body looks along y, so these are the right and up of someone who faces it. Their normal
  // (right times up) points at them, out of the cloth.
  const right = unit(options.right ?? { x: -1, y: 0, z: 0 }, 'right');
  const up = unit(options.up ?? { x: 0, y: 0, z: 1 }, 'up');
  if (Math.abs(right[0] * up[0] + right[1] * up[1] + right[2] * up[2]) > 0.005) {
    throw new TypeError('Player.cutModel: right and up are at right angles');
  }
  const cut = {
    // The game's file names are the same in any case.
    model: model.toLowerCase(),
    origin: position(vector(options.origin, 'origin', MAX_REACH)),
    right: position(right),
    up: position(up),
    points,
    closed,
    falls: fallsOf(options.falls ?? FALLS[0]),
    depth: number(depth, 'depth', 0.001, 0.6),
    duration: number(duration, 'duration', 0, 60),
    look: settings(options.look, 'look', LOOK),
    piece: settings(options.piece, 'piece', PIECE),
  };
  return options.upTo === undefined ? leadsOn(cut) : { ...cut, upTo: wayOf(options.upTo, cut) };
}

// A line all in one place cuts nothing; only one that waits can still be led on from there.
function leadsOn(cut) {
  if (lengthOf(cut) === 0) {
    throw new TypeError('Cut: the points of a line that does not wait lie in several places');
  }
  return cut;
}

// The line's points in order, a closed one's first point again at the end.
function lineOf(cut) {
  return cut.closed ? [...cut.points, cut.points[0]] : cut.points;
}

function lengthOf(cut) {
  const line = lineOf(cut);
  return line
    .slice(1)
    .reduce((sum, to, index) => sum + Math.hypot(to.x - line[index].x, to.y - line[index].y), 0);
}

// How far the blades go: at most to the end of the line.
function wayOf(upTo, cut) {
  return rounded(Math.min(number(upTo, 'upTo', 0, MAX_WAY), lengthOf(cut)));
}

function position([x, y, z]) {
  return { x, y, z };
}

// The first `way` metres of the line, always an open one.
function startOf(cut, way) {
  const line = lineOf(cut);
  const points = [line[0]];
  let left = way;
  for (let index = 1; index < line.length && left > 0; ++index) {
    const from = line[index - 1];
    const to = line[index];
    const length = Math.hypot(to.x - from.x, to.y - from.y);
    const share = length > left ? left / length : 1;
    if (length > 0) {
      points.push({
        x: rounded(from.x + (to.x - from.x) * share),
        y: rounded(from.y + (to.y - from.y) * share),
      });
    }
    left -= length;
  }
  return distinct(points);
}

// The cut ended where its blades stand, or null when they cut nothing yet. One made at once is not
// opened now either.
function endedCut(cut, duration = Math.min(cut.duration, END_SECONDS)) {
  const { upTo, ...rest } = cut;
  if (upTo < LEAST_WAY) {
    return null;
  }
  return upTo >= rounded(lengthOf(cut))
    ? { ...rest, duration }
    : { ...rest, points: startOf(cut, upTo), closed: false, duration };
}

// Player.continueCut: `cuts` with the cut `id` led on as `options` say.
function withCutLedOn(cuts, id, options, limits = LIMITS) {
  if (options === null || typeof options !== 'object') {
    throw new TypeError('Player.continueCut takes { points, closed, falls, upTo, duration }');
  }
  const { points: ahead } = options;
  const waiting = cuts.find((one) => one.id === id);
  if (waiting?.upTo === undefined) {
    throw new RangeError('Player.continueCut: no cut with this id waits to go on');
  }
  const cut = { ...waiting, falls: fallsOf(options.falls ?? waiting.falls) };
  const { upTo, ...rest } = cut;
  const next = { ...rest, duration: number(options.duration ?? 3, 'duration', 0, 60) };
  if (ahead !== undefined) {
    const way = pointsOf(ahead, 0, limits);
    if (way.length === 0) {
      const ended = endedCut(cut, options.duration === undefined ? undefined : next.duration);
      // The end can lie between two points and so be longer. A cut can always be ended: a client
      // takes a longer field than any limit allows (kMaxModelCutsField).
      return cuts.flatMap((one) => (one === waiting ? ended ?? [] : one));
    }
    const points = distinct([...startOf(cut, upTo), ...way]);
    next.closed = closedOf(options.closed ?? false);
    if (!fits(points, next.closed, limits)) {
      throw new RangeError(
        `Player.continueCut: a line has 2 to ${limits.points} points in all, a closed one 3 to ${
          limits.points - 1
        }`,
      );
    }
    next.points = points;
  }
  if (options.upTo !== undefined) {
    next.upTo = wayOf(options.upTo, next);
  } else {
    leadsOn(next);
  }
  const led = cuts.map((one) => (one === waiting ? next : one));
  // The line it had can always be cut on, for the same reason.
  return ahead === undefined ? led : checked(led, limits);
}

// The cuts with one more, { id, ...cut }.
function withCut(cuts, id, cut, limits = LIMITS) {
  const before = cuts.flatMap((one) =>
    one.model === cut.model && one.upTo !== undefined ? endedCut(one) ?? [] : one,
  );
  if (before.length >= limits.cuts) {
    throw new RangeError(`Player.cutModel: a player has at most ${limits.cuts} cuts at a time`);
  }
  return checked([...before, { id, ...cut }], limits);
}

// Player.setModelPiece: `cuts` with what becomes of the piece the cut `id` takes off. A cut keeps
// it as `fate`: 'gone', { holder, hand }, or none for a piece that falls. A piece can always be
// taken, as a cut can always be ended.
function withPiece(cuts, id, options) {
  const cut = cuts.find((one) => one.id === id);
  if (!cut) {
    throw new RangeError('Player.setModelPiece: the player has no cut with this id');
  }
  return cuts.map((one) => (one === cut ? { ...one, fate: fateOf(options) } : one));
}

// `cuts` after the player `id` left: the pieces they held fall. Null when they held none.
function letGo(cuts, id) {
  if (!cuts.some((cut) => cut.fate?.holder === id)) {
    return null;
  }
  return cuts.map((cut) => (cut.fate?.holder === id ? { ...cut, fate: undefined } : cut));
}

// A null of C# and Lua comes as undefined.
function fateOf(options) {
  if (options === null || options === undefined) {
    return 'gone';
  }
  if (typeof options !== 'object') {
    throw new TypeError('Player.setModelPiece takes { holder, hand }, or null');
  }
  const { holder = null, hand = 'right' } = options;
  if (hand !== 'right' && hand !== 'left') {
    throw new TypeError("Player.setModelPiece: hand is 'right' or 'left'");
  }
  return holder === null ? undefined : { holder: holder.id, hand };
}

// The cuts as scripts get them.
function given(cuts) {
  return cuts.map(({ fate, ...cut }) => structuredClone(cut));
}

function checked(cuts, limits) {
  // Counted with the longest id, so cuts given back with new ids fit where they did before.
  const longest = cuts.map((cut) => ({ ...cut, id: MAX_ID }));
  if (fieldOf(longest).length + stepsOf(longest).length > limits.size) {
    throw new RangeError('Cut: the cuts have too many points together');
  }
  return cuts;
}

// Player.setCutLimits: the limits after `options`, what it leaves out as LIMITS has it.
function limitsOf(options) {
  if (options === null || options === undefined) {
    return LIMITS;
  }
  if (typeof options !== 'object') {
    throw new TypeError('Player.setCutLimits takes { cuts, points, size }, or null');
  }
  const { cuts = LIMITS.cuts, points = LIMITS.points, size = LIMITS.size } = options;
  const limits = { cuts, points, size };
  const least = { cuts: 0, points: 4, size: 0 };
  for (const [name, value] of Object.entries(limits)) {
    if (!Number.isInteger(value) || value < least[name] || value > MOST[name]) {
      throw new TypeError(
        `Player.setCutLimits: ${name} is a whole number from ${least[name]} to ${MOST[name]}`,
      );
    }
  }
  return Object.freeze(limits);
}

function fateText(fate) {
  return fate === 'gone' ? fate : `${fate.holder},${fate.hand === 'left' ? 1 : 0}`;
}

// <closed> of the field (model_cuts.hpp).
function sideOf({ closed, falls }) {
  return closed ? 1 : { right: 0, left: 2, smaller: 3 }[falls];
}

function milliseconds({ duration }) {
  return Math.round(duration * 1000);
}

function entryOf(cut) {
  const look = [...tuned(cut.look, LOOK), ...tuned(cut.piece, PIECE)].join(',');
  const ending = cut.fate === undefined ? [look] : [look, fateText(cut.fate)];
  return [
    cut.id,
    cut.model,
    sideOf(cut),
    cut.upTo === undefined ? milliseconds(cut) : '',
    Math.round(cut.depth * 1000),
    integers(Object.values(cut.origin), 1000),
    integers(Object.values(cut.right), 10000),
    integers(Object.values(cut.up), 10000),
    cut.points.map((point) => integers([point.x, point.y], 10000)).join(' '),
    ...(ending.join('') === '' ? [] : ending),
  ].join('|');
}

function fieldOf(cuts) {
  return cuts.map(entryOf).join(';');
}

// How far the blades of the cuts that wait go now, a field of its own: it changes often.
function stepsOf(cuts) {
  return cuts
    .filter((cut) => cut.upTo !== undefined)
    .map((cut) => `${cut.id},${milliseconds(cut)},${Math.round(cut.upTo * 10000)}`)
    .join(';');
}

function isArea(value) {
  return typeof value === 'number' && value > 0 && value <= MOST_AREA;
}

// What a player's game says of the piece a cut took off, or null when it cannot be true.
function pieceOf(cuts, report, player) {
  const cut = cuts.find((one) => one.id === report?.cut);
  if (!cut || cut.upTo !== undefined || cut.duration === 0 || !player) {
    return null;
  }
  const { x, y, z } = report.position ?? {};
  const known = [x, y, z].every(Number.isFinite);
  const away = Math.hypot(x - player.x, y - player.y, z - player.z);
  if (!known || !(away <= PIECE_REACH) || !isArea(report.area)) {
    return null;
  }
  // A late word on what the script has changed since is no longer true.
  const state = stateOf(cut);
  if (report.state !== state) {
    return null;
  }
  return { cut: cut.id, model: cut.model, state, position: { x, y, z }, area: report.area };
}

function stateOf({ fate }) {
  if (fate === undefined) {
    return 'lies';
  }
  return fate === 'gone' ? 'gone' : 'held';
}

module.exports = {
  LIMITS,
  limitsOf,
  pieceOf,
  cutOf,
  withCut,
  withCutLedOn,
  withPiece,
  letGo,
  given,
  fieldOf,
  stepsOf,
};
