'use strict';

// How the models on a player's body are reshaped: Player.setModelShape.
//
// The server keeps it in the player's NetworkPlayer field "modelShapes"
// (kcd2s/integration/model_shapes.hpp describes it), one entry for each layer.

const MAX_FIELD = 2000;
const MAX_LAYERS = 8;
const MAX_MODELS = 16;
const MAX_PARTS = 8;
const MAX_SECONDS = 60;
const MAX_FILE = 160;
// How much longer or shorter shapes may make a bone, as a share of its length: what a server allows
// until a script says otherwise (Player.setShapeLimits), and the most a client takes.
const LIMITS = Object.freeze({ length: 0.1 });
const MOST_LENGTH = 0.5;
const MAX_MODEL = 96;
// No folder or name begins with a dot, so a file has one path only.
const FILE = /^objects\/kcds(\/[a-z0-9_-][a-z0-9_\-.]*){2,}$/;
const MODEL = /^[a-z0-9_\-.]+\.skin$/;
const NAME = /^[a-z0-9_]{1,24}$/;

function refuse(what) {
  throw new TypeError(`Player.setModelShape: ${what}`);
}

function thousandths(value, name, high) {
  if (typeof value !== 'number' || !(value >= 0 && value <= high)) {
    refuse(`${name} is a number from 0 to ${high}`);
  }
  return Math.round(value * 1000);
}

function layerOf(name) {
  if (typeof name !== 'string' || !NAME.test(name)) {
    refuse('layer is a name of up to 24 lower case letters, digits and _');
  }
  return name;
}

function fileOf(value) {
  const file = typeof value === 'string' ? value.replace(/\\/g, '/').toLowerCase() : '';
  if (file.length > MAX_FILE || !FILE.test(file) || !file.endsWith('.json')) {
    refuse('file is a streamed file, objects/kcds/<resource>/<name>.json');
  }
  return file;
}

function modelsOf(value) {
  if (value === undefined) {
    return '';
  }
  const models = Array.isArray(value)
    ? Array.from(value, (model) => String(model).toLowerCase())
    : [];
  const known = models.every((model) => model.length <= MAX_MODEL && MODEL.test(model));
  if (models.length === 0 || models.length > MAX_MODELS || !known) {
    refuse(`models is 1 to ${MAX_MODELS} file names of .skin models`);
  }
  return models.join(',');
}

function partsOf(parts) {
  if (typeof parts !== 'object' || Array.isArray(parts)) {
    refuse('parts is { <name>: 0 to 1 }');
  }
  const names = Object.keys(parts);
  if (names.length > MAX_PARTS || !names.every((name) => NAME.test(name))) {
    refuse(`parts has up to ${MAX_PARTS} names of lower case letters, digits and _`);
  }
  return names
    .map((name) => [name, thousandths(parts[name], name, 1)])
    .filter(([, amount]) => amount > 0)
    .map(([name, amount]) => `${name}=${amount}`);
}

// The entry of a layer. Throws a TypeError for one no client could show.
function entryOf(layer, options) {
  if (typeof options !== 'object') {
    refuse('options is an object or null');
  }
  const duration = thousandths(options.duration ?? 2, 'duration', MAX_SECONDS);
  const file = fileOf(options.file);
  return [
    layerOf(layer),
    duration,
    file,
    modelsOf(options.models),
    ...partsOf(options.parts ?? {}),
  ].join('|');
}

// The layers (name to entry) with one set, or taken away for null (nil in Lua comes as
// undefined).
function withLayer(layers, layer, options) {
  const next = new Map(layers);
  if (options === null || options === undefined) {
    next.delete(layerOf(layer));
    return next;
  }
  next.set(layer, entryOf(layer, options));
  if (next.size > MAX_LAYERS) {
    throw new RangeError(`Player.setModelShape: a player has up to ${MAX_LAYERS} layers`);
  }
  if (fieldOf(next, { length: MOST_LENGTH }).length > MAX_FIELD) {
    throw new RangeError('Player.setModelShape: the layers name too many models and parts');
  }
  return next;
}

function fieldOf(layers, limits = LIMITS) {
  const entries = [...layers.values()];
  return entries.length === 0 ? '' : [Math.round(limits.length * 1000), ...entries].join(';');
}

// Player.setShapeLimits: the limits after `options`, what it leaves out as LIMITS has it.
function limitsOf(options) {
  if (options === null || options === undefined) {
    return LIMITS;
  }
  if (typeof options !== 'object') {
    throw new TypeError('Player.setShapeLimits takes { length }, or null');
  }
  const { length = LIMITS.length } = options;
  if (typeof length !== 'number' || !(length >= 0 && length <= MOST_LENGTH)) {
    throw new TypeError(`Player.setShapeLimits: length is a number from 0 to ${MOST_LENGTH}`);
  }
  // As exact as it goes over the network, never above what was asked for.
  return Object.freeze({ length: Math.floor(length * 1000 + 1e-6) / 1000 });
}

// The layers as setModelShape takes them, each with its name, in their order: of two that place the
// same model the last one does.
function shapesOf(layers) {
  return Array.from(layers.values(), (entry) => {
    const [layer, duration, file, models, ...parts] = entry.split('|');
    const shape = {
      layer,
      file,
      parts: Object.fromEntries(
        parts.map((part) => {
          const [name, amount] = part.split('=');
          return [name, Number(amount) / 1000];
        }),
      ),
      duration: Number(duration) / 1000,
    };
    return models === '' ? shape : { ...shape, models: models.split(',') };
  });
}

module.exports = { LIMITS, fieldOf, limitsOf, shapesOf, withLayer };
