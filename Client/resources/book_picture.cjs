'use strict';

// A picture a script makes while it runs (Book.image({ rgba, width, height })): its pixels as an
// uncompressed 32-bit .dds (B, G, R, A bytes, as the game's texture loader reads A8R8G8B8), the
// format the book screen loads like a shipped picture. Its file name comes from its bytes, so the
// same picture is sent and mounted once.

// The largest side of a picture, in pixels.
const MAX_SIDE = 2048;
const HEADER = 128;

function pictureOf(source) {
  if (source === null || typeof source !== 'object') {
    throw new TypeError('Book: image takes a .dds path or { rgba, width, height }');
  }
  for (const key of Object.keys(source)) {
    if (!['rgba', 'width', 'height'].includes(key)) {
      throw new TypeError(`Book: unknown image field ${key}`);
    }
  }
  const { rgba, width, height } = source;
  for (const [name, side] of [
    ['width', width],
    ['height', height],
  ]) {
    if (!Number.isInteger(side) || side < 1 || side > MAX_SIDE) {
      throw new RangeError(`Book: image ${name} must be an integer from 1 to ${MAX_SIDE}`);
    }
  }
  const pixels =
    rgba instanceof Uint8Array || rgba instanceof Uint8ClampedArray || Array.isArray(rgba);
  if (!pixels || rgba.length !== width * height * 4) {
    throw new TypeError('Book: image rgba must hold width * height * 4 bytes (R, G, B, A)');
  }
  return { rgba, width, height };
}

// The .dds file of the picture.
function ddsOf({ rgba, width, height }) {
  const bytes = new Uint8Array(HEADER + width * height * 4);
  const view = new DataView(bytes.buffer);
  bytes.set([0x44, 0x44, 0x53, 0x20], 0); // "DDS "
  view.setUint32(4, 124, true); // header size
  view.setUint32(8, 0x100f, true); // caps, height, width, pitch, pixel format
  view.setUint32(12, height, true);
  view.setUint32(16, width, true);
  view.setUint32(20, width * 4, true); // pitch
  view.setUint32(76, 32, true); // pixel format size
  view.setUint32(80, 0x41, true); // RGB with alpha
  view.setUint32(88, 32, true); // bits per pixel
  view.setUint32(92, 0x00ff0000, true); // red mask
  view.setUint32(96, 0x0000ff00, true); // green mask
  view.setUint32(100, 0x000000ff, true); // blue mask
  view.setUint32(104, 0xff000000, true); // alpha mask
  view.setUint32(108, 0x1000, true); // a texture
  for (let at = 0; at < width * height * 4; at += 4) {
    const value = (index) => Math.max(0, Math.min(255, Number(rgba[at + index]) | 0));
    bytes[HEADER + at] = value(2);
    bytes[HEADER + at + 1] = value(1);
    bytes[HEADER + at + 2] = value(0);
    bytes[HEADER + at + 3] = value(3);
  }
  return bytes;
}

// A name from the bytes (FNV-1a, 32 bits, as hex), for the picture's file.
function nameOf(bytes) {
  let hash = 0x811c9dc5;
  for (const byte of bytes) {
    hash ^= byte;
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  return `kcds_made/${hash.toString(16).padStart(8, '0')}_${bytes.length}.dds`;
}

module.exports = { pictureOf, ddsOf, nameOf, MAX_SIDE };
