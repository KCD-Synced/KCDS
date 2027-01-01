'use strict';

const { ScreenEffects } = require('./screen_effects.cjs');
const { hudRect } = require('./hud_rects.cjs');

// Points nearer the camera than this, or behind it, have no place on screen.
const NEAR_PLANE = 0.01;

// The character panel's limits (the game client keeps to the same).
const STAT_MOST = 64;
const STAT_LABEL_MOST = 64;
const STAT_VALUE_MOST = 9999;
const STAT_ICON_MOST = 1024;

function statName(name) {
  return typeof name === 'string' && name.length > 0 && name.length <= STAT_LABEL_MOST;
}

// The rows of Hud.setCharacterStats, checked and copied: null, or { hide, set } for the inventory
// panel, with `list` for the Player screen's list when it is not to follow the panel: its own
// { hide, set }, or null for the game's own list.
function characterStatsOf(rows) {
  if (rows === null) {
    return null;
  }
  if (typeof rows !== 'object' || Array.isArray(rows)) {
    throw new TypeError('Hud.setCharacterStats takes { hide, set, list } or null');
  }
  for (const key of Object.keys(rows)) {
    if (key !== 'hide' && key !== 'set' && key !== 'list') {
      throw new TypeError(`Hud.setCharacterStats: unknown key ${key}`);
    }
  }
  const panel = statRowsOf(rows, true);
  if (rows.list === undefined) {
    return panel;
  }
  if (rows.list === null) {
    return { ...panel, list: null };
  }
  if (typeof rows.list !== 'object' || Array.isArray(rows.list)) {
    throw new TypeError('Hud.setCharacterStats: list takes { hide, set } or null');
  }
  for (const key of Object.keys(rows.list)) {
    if (key !== 'hide' && key !== 'set') {
      throw new TypeError(`Hud.setCharacterStats: unknown key list.${key}`);
    }
  }
  return { ...panel, list: statRowsOf(rows.list, false) };
}

// A set row's icon: a .dds the resource ships, or an img:// / imgps:// address of the game's files.
function statIcon(icon) {
  if (typeof icon !== 'string' || icon.length === 0 || icon.length > STAT_ICON_MOST) {
    return false;
  }
  if (icon.includes('..') || icon.includes('\\')) {
    return false;
  }
  return /^img(ps)?:\/\/./i.test(icon) || /\.dds$/i.test(icon);
}

// { hide, set } checked and copied; a set row's `icon` only on the panel (`icons`), whose rows have
// icons (the Player screen's list has none).
function statRowsOf(rows, icons) {
  const hide = rows.hide ?? [];
  if (!Array.isArray(hide) || hide.length > STAT_MOST || !hide.every(statName)) {
    throw new TypeError(`Hud.setCharacterStats: hide is up to ${STAT_MOST} stat names`);
  }
  const set = rows.set ?? [];
  if (!Array.isArray(set) || set.length > STAT_MOST) {
    throw new TypeError(`Hud.setCharacterStats: set is up to ${STAT_MOST} rows`);
  }
  return {
    hide: [...hide],
    set: set.map((row) => {
      const { stat, label } = row ?? {};
      const value = row?.value ?? 0;
      if (!statName(stat)) {
        throw new TypeError("Hud.setCharacterStats: a set row's stat is a stat name");
      }
      if (!statName(label)) {
        throw new TypeError(
          `Hud.setCharacterStats: a set row's label is text of 1 to ${STAT_LABEL_MOST}`,
        );
      }
      if (!Number.isFinite(value) || Math.abs(value) > STAT_VALUE_MOST) {
        throw new RangeError(
          `Hud.setCharacterStats: a set row's value is a number up to ${STAT_VALUE_MOST}`,
        );
      }
      if (row.icon === undefined || row.icon === null) {
        return { stat, label, value: Math.trunc(value) };
      }
      if (!icons) {
        throw new TypeError("Hud.setCharacterStats: an icon is for the panel's rows, not list's");
      }
      if (!statIcon(row.icon)) {
        throw new TypeError(
          "Hud.setCharacterStats: a set row's icon is a shipped .dds or an img:// address",
        );
      }
      return { stat, label, value: Math.trunc(value), icon: row.icon };
    }),
  };
}

// The rows as the game client takes them: a set row's shipped .dds icon as the img:// address the
// game mounts it at (as NativeElement.load does).
function characterStatsMessage(rows, shipImage) {
  if (rows === null || !rows.set.some((row) => row.icon !== undefined)) {
    return rows;
  }
  return {
    ...rows,
    set: rows.set.map((row) => {
      if (row.icon === undefined || /^img(ps)?:\/\//i.test(row.icon)) {
        return row;
      }
      return { ...row, icon: `img://Libs/UI/Textures/Books/Unique/${shipImage(row.icon)}_ui.dds` };
    }),
  };
}

// Projects a world point with the view camera the game client reported: matrix rows
// [rx fx ux px, ry fy uy py, rz fz uz pz] (right, forward and up axes, position) and the
// vertical field of view in radians, onto a client area of size pixels.
function project(camera, size, point) {
  const { m, fov } = camera;
  const dx = point.x - m[3];
  const dy = point.y - m[7];
  const dz = point.z - m[11];
  const right = dx * m[0] + dy * m[4] + dz * m[8];
  const forward = dx * m[1] + dy * m[5] + dz * m[9];
  const up = dx * m[2] + dy * m[6] + dz * m[10];
  if (forward <= NEAR_PLANE) {
    return null;
  }
  const tanHalf = Math.tan(fov / 2);
  const aspect = size.width / size.height;
  const x = (1 + right / (forward * tanHalf * aspect)) * 0.5 * size.width;
  const y = (1 - up / (forward * tanHalf)) * 0.5 * size.height;
  const onScreen = x >= 0 && x <= size.width && y >= 0 && y <= size.height;
  return { x, y, onScreen };
}

// The client-only Hud global: the game's own HUD messages.
//
// Each message call goes to the game client ({ op: 'hud', call, args }), which runs it in the
// engine's script system on the engine thread: the HUD movie's methods through the game's
// FlashUI binding, tutorials through the game's own tutorial functions. The game client
// reports whether the HUD exists ({ op: 'hudHost', ready }); without it, in the main menu and
// across a level load, every message call returns false and sends nothing.
//
// HUD elements are hidden per resource: the game client gets every element some resource hides
// ({ op: 'hudHidden', elements, shown }) and hides them again before every frame, since the game
// sets their visibility itself; `shown` are those a resource shows only while the local player
// aims ('rangedOnly'), drawn every frame while it does. A stopping resource releases its elements.
//
// Screen effects (screen_effects.cjs) need no HUD; they go when the level changes, which is
// when the HUD goes away.
//
// Whether the game draws a part of its HUD (isShown, nativeHudShown) comes from the game client,
// which looks at the HUD movie every frame and tells each change ({ op: 'hudShown', part, shown },
// every part to a new session): reading it never waits for the game, unlike rect.

// The HUD parts isShown tells of: the whole HUD, the health and stamina frame, the compass
// and the game's photo mode, which is open while 'photoMode' is shown.
const SHOWN_PARTS = Object.freeze(['hud', 'vitals', 'compass', 'photoMode']);

// The HUD movie's clips a resource may hide, by the game's own names.
const ELEMENTS = new Set([
  'Compass',
  'Stats',
  'QAMWeapon',
  'QAMFood',
  'Subtitles',
  'InfoText',
  'GameLog',
  'Hints',
  'DialogLeft',
  'DialogRight',
  'Cursor',
  // Parts of the Cursor: the crosshair, its outline, and the melee combat star with its lock.
  'CursorCross',
  'CursorOutline',
  'CombatCursorCross',
  'Crime',
  'Wanted',
  'PopUpBackground',
  'TutorialMessage',
  'FancyEvent',
  'SkillCheck',
  'ItemTransfer',
  'Buffs',
  'CommonEvent',
  'DiceCursor',
  'Trespassing',
  'RatioStrips',
  'ShootingContest',
  'Bubbles',
  'TutorialInDialog',
  'DiceContainer',
  'Vignette',
  // The opponent's health bar beside the player's own in a fight (its bar and its break).
  'OpponentHealth',
  // The speaker's name before the subtitles: the game's setting, held off while hidden.
  'SpeakerName',
  // The melee star's directions and the signs of a perfect block and a riposte: the game's combat
  // cursor mode, held at its hardcore mode while hidden. The lock on the opponent stays.
  'CombatDirections',
]);

// A part that is several of the HUD's clips.
const CLIPS_OF = new Map([
  ['OpponentHealth', ['OpponentHealthBarContainer', 'OpponentHealthBreakContainer']],
]);

// The HUD's clips of elements, a part's own clips in its place.
function clipsOf(names) {
  return [...new Set(names.flatMap((name) => CLIPS_OF.get(name) ?? [name]))].sort();
}

function element(value) {
  if (typeof value !== 'string') {
    throw new TypeError('Hud: element must be a string');
  }
  if (!ELEMENTS.has(value)) {
    throw new RangeError(`Hud: unknown HUD element ${value}`);
  }
  return value;
}

function text(value, name) {
  if (typeof value !== 'string') {
    throw new TypeError(`Hud: ${name} must be a string`);
  }
  return value;
}

// A whole number; fallback when it is left out and the parameter is optional.
function integer(value, name, fallback) {
  if (value === undefined && fallback !== undefined) {
    return fallback;
  }
  if (typeof value !== 'number' || !Number.isFinite(value)) {
    throw new TypeError(`Hud: ${name} must be a finite number`);
  }
  return Math.trunc(value);
}

// The game's shooting contest table (its HUD's ShowShootingContestTable and the others): the
// player and at most two opponents. A seat left out shows nobody.
const CONTEST_OPPONENTS = 2;

function contestant(value, name, fields) {
  if (!value || typeof value !== 'object') {
    throw new TypeError(`Hud: ${name} must be an object`);
  }
  const out = {};
  for (const field of fields) {
    out[field] =
      field === 'name'
        ? text(value.name ?? '', `${name}.name`)
        : integer(value[field], `${name}.${field}`, 0);
  }
  return out;
}

// { player, opponents } of a contest table: the player and two opponent seats, each with fields.
function contestTable(table, fields) {
  if (!table || typeof table !== 'object') {
    throw new TypeError('Hud: the shooting contest table must be an object');
  }
  const opponents = table.opponents ?? [];
  if (!Array.isArray(opponents) || opponents.length > CONTEST_OPPONENTS) {
    throw new TypeError(`Hud: opponents must be an array of at most ${CONTEST_OPPONENTS}`);
  }
  const seats = [];
  for (let index = 0; index < CONTEST_OPPONENTS; index += 1) {
    const opponent = opponents[index];
    seats.push(
      opponent === undefined
        ? contestant({}, `opponents[${index}]`, fields)
        : contestant(opponent, `opponents[${index}]`, fields),
    );
  }
  return { player: contestant(table.player, 'player', fields), opponents: seats };
}

// A place on the target, -1 to 1 across and up.
function targetSpot(value, name) {
  const spot = finiteNumber(value, name);
  if (spot < -1 || spot > 1) {
    throw new RangeError(`Hud: ${name} must be from -1 to 1`);
  }
  return spot;
}

function finiteNumber(value, name) {
  if (typeof value !== 'number' || !Number.isFinite(value)) {
    throw new TypeError(`Hud: ${name} must be a finite number`);
  }
  return value;
}

// The game's own ShowLevelXpGain types: 5 for the four stats, 7 for skills (WHGame 1.5.5).
// Types 0-4 are never used by the game and draw off the HUD's edge.
const STAT_XP_TYPE = 5;
const SKILL_XP_TYPE = 7;
const STATS = new Set(['str', 'strength', 'agi', 'agility', 'vit', 'vitality', 'spe', 'speech']);

function xpGainType(stat) {
  const name = stat.toLowerCase().replace(/^stat_/, '');
  return STATS.has(name) ? STAT_XP_TYPE : SKILL_XP_TYPE;
}

// Adds or takes away `owner` among the resources holding `name` in `map`.
function holdBy(map, owner, name, on) {
  const owners = map.get(name) ?? new Set();
  if (on) {
    owners.add(owner);
    map.set(name, owners);
  } else {
    owners.delete(owner);
    if (owners.size === 0) {
      map.delete(name);
    }
  }
}

class ResourceHud {
  constructor({
    send,
    now,
    timers,
    screenSize = () => ({ width: 0, height: 0 }),
    emit = () => {},
    ask = () => null,
    shipImage = null,
  }) {
    this.send = send;
    // (resource, path): a .dds the resource ships mounted for the game's movies; its name.
    this.shipImage = shipImage;
    // A synchronous request to the game client (Hud.rect reads the HUD movie).
    this.ask = ask;
    this.emit = emit;
    // The local character's monologue: suppressed until a resource enables it for the session.
    this.monologue = false;
    // Story cutscenes a quest plays: suppressed until a resource enables them for the session.
    this.storyCutscenes = false;
    // The game's own XP notices: off until a resource enables them for the session.
    this.xpNotices = false;
    // How close a person must be for the HUD to name them (setNpcNameRange): null, the game's.
    this.npcNameRange = null;
    // The horse inspect screen compares with the player's horse (setHorseCompare).
    this.horseCompare = true;
    // The character panel's rows a resource set (setCharacterStats), null for the game's own.
    this.characterStats = null;
    this.screenSize = screenSize;
    this.camera = null;
    this.cameraWanted = false;
    this.cameraStreamed = false;
    this.screen = new ScreenEffects({ send, now, timers });
    this.ready = false;
    this.gameDialogue = false;
    // element -> the resources hiding it
    this.hidden = new Map();
    // element -> the resources showing it only while the local player aims (setHudPart
    // 'rangedOnly')
    this.rangedOnly = new Map();
    // Whether the local player aims a ranged weapon or works a siege engine (localAim).
    this.aiming = false;
    // The elements last sent to the game client, hidden and shown, as one string (none at first).
    this.published = '|';
    // part -> whether the game draws it, as the game client last told (none shown at first).
    this.partsShown = new Map();
  }

  // { op: 'hudShown', part, shown }: the game client saw a HUD part shown or hidden, raised as
  // nativeHudShown(part, shown) when it changes what scripts knew.
  receiveShown({ part, shown }) {
    if (!SHOWN_PARTS.includes(part) || typeof shown !== 'boolean') {
      return;
    }
    if ((this.partsShown.get(part) === true) === shown) {
      return;
    }
    this.partsShown.set(part, shown);
    this.emit('nativeHudShown', [part, shown]);
  }

  // Whether the game draws a HUD part now, as the game client last told (no wait for the game).
  isShown(part) {
    if (!SHOWN_PARTS.includes(part)) {
      throw new TypeError(`Hud.isShown part is one of ${SHOWN_PARTS.join(', ')}`);
    }
    return this.partsShown.get(part) === true;
  }

  // The elements hidden now: those a resource hides, and while the local player does not aim,
  // those a resource shows only while aiming.
  hiddenNow() {
    const names = new Set(this.hidden.keys());
    if (!this.aiming) {
      for (const name of this.rangedOnly.keys()) {
        names.add(name);
      }
    }
    return [...names].sort();
  }

  // The elements drawn now because the local player aims: the game takes its cursor away while a
  // bow is drawn, so the game client draws these again every frame.
  shownNow() {
    if (!this.aiming) {
      return [];
    }
    return [...this.rangedOnly.keys()].filter((name) => !this.hidden.has(name)).sort();
  }

  publishHidden() {
    const elements = clipsOf(this.hiddenNow());
    const shown = clipsOf(this.shownNow());
    const key = `${elements.join(',')}|${shown.join(',')}`;
    if (key === this.published) {
      return;
    }
    this.published = key;
    this.send({ op: 'hudHidden', elements, shown });
  }

  setHidden(owner, name, hide) {
    holdBy(this.hidden, owner, name, hide);
    this.publishHidden();
  }

  // A resource's choice for an element: 'shown', 'hidden' or 'rangedOnly'.
  setPartMode(owner, name, mode) {
    holdBy(this.hidden, owner, name, mode === 'hidden');
    holdBy(this.rangedOnly, owner, name, mode === 'rangedOnly');
    this.publishHidden();
  }

  // Whether an element is drawn now as the resources set it.
  partShown(name) {
    return !this.hidden.has(name) && (this.aiming || !this.rangedOnly.has(name));
  }

  // { op: 'localAim', aiming } from the game client: the 'rangedOnly' elements follow it.
  setAiming(aiming) {
    this.aiming = aiming;
    this.publishHidden();
  }

  // The resource stopped: the elements it hid or showed only while aiming are released.
  removeOwner(owner) {
    this.screen.removeAll(owner);
    for (const map of [this.hidden, this.rangedOnly]) {
      for (const name of [...map.keys()]) {
        holdBy(map, owner, name, false);
      }
    }
    this.publishHidden();
  }

  // The view camera this frame: { m: [12 numbers], fov }, or none outside a world.
  receiveCamera({ m, fov }) {
    const valid = Array.isArray(m) && m.length === 12 && m.every(Number.isFinite);
    this.camera = valid && Number.isFinite(fov) && fov > 0 ? { m, fov } : null;
    this.cameraStreamed = true;
  }

  // The camera the game client streams, without waiting for the game: { m, fov }, null outside a
  // world, or undefined until the first one arrived (the stream starts with this first ask).
  streamedCamera() {
    if (!this.cameraWanted) {
      this.cameraWanted = true;
      this.send({ op: 'cameraWanted' });
    }
    return this.cameraStreamed ? this.camera : undefined;
  }

  worldToScreen(point) {
    if (point === null || typeof point !== 'object') {
      throw new TypeError('Hud: point must be a Vector3');
    }
    for (const key of ['x', 'y', 'z']) {
      if (typeof point[key] !== 'number' || !Number.isFinite(point[key])) {
        throw new TypeError('Hud: point must be a Vector3');
      }
    }
    if (!this.cameraWanted) {
      // The game client streams the camera only once a resource projects a point.
      this.cameraWanted = true;
      this.send({ op: 'cameraWanted' });
    }
    const size = this.screenSize();
    if (!this.camera || !(size.width > 0) || !(size.height > 0)) {
      return null;
    }
    return project(this.camera, size, point);
  }

  receiveHost({ ready, dialogue }) {
    if (this.ready && !ready) {
      this.screen.clear();
      this.monologue = false;
      this.storyCutscenes = false;
      this.xpNotices = false;
      this.npcNameRange = null;
    }
    // A new session compares with the player's horse again, as the game does.
    if (!this.ready && ready && !this.horseCompare) {
      this.setHorseCompare(true);
    }
    if (!this.ready && ready && this.characterStats !== null) {
      this.setCharacterStats(null);
    }
    this.ready = Boolean(ready);
    this.gameDialogue = Boolean(dialogue);
  }

  setMonologue(enabled) {
    this.monologue = enabled;
    this.send({ op: 'hudMonologue', enabled });
  }

  setStoryCutscenes(enabled) {
    this.storyCutscenes = enabled;
    this.send({ op: 'hudStoryCutscenes', enabled });
  }

  setXpNotices(enabled) {
    this.xpNotices = enabled;
    this.send({ op: 'hudXpNotices', enabled });
  }

  setNpcNameRange(range) {
    this.npcNameRange = range;
    this.send({ op: 'hudNpcNameRange', range });
  }

  // { op: 'hudStoryCutsceneSuppressed', cutscene }: a quest's cutscene was kept from playing (its
  // quest went on as if it had played).
  receiveStoryCutsceneSuppressed({ cutscene }) {
    if (typeof cutscene !== 'string' || this.storyCutscenes) {
      return;
    }
    this.emit('storyCutsceneSuppressed', [cutscene]);
  }

  // The horse inspect screen's "My horse" column: the player's own horse
  // (a server horse given to them included) next to the one looked at, or "-" when turned off.
  setHorseCompare(enabled) {
    this.horseCompare = enabled;
    this.send({ op: 'hudHorseCompare', enabled });
  }

  // The inventory's character panel: the game's stats hidden, and a resource's label and value in
  // a stat's place, from the next time the game fills the panel.
  setCharacterStats(rows, sent = rows) {
    this.characterStats = rows;
    this.send({ op: 'hudCharacterStats', rows: sent });
  }

  // { op: 'hudMonologueSuppressed', textKey, text }: a remark of the local character was kept
  // silent. The game client picks one line of the request's pool, as the game would have, and
  // localizes it; a request with no line of its own comes as its metarole with no text.
  receiveMonologueSuppressed({ textKey, text }) {
    if (typeof textKey !== 'string' || this.monologue) {
      return;
    }
    this.emit('monologueSuppressed', [typeof text === 'string' ? text : '', textKey]);
  }

  call(name, args) {
    if (!this.ready) {
      return false;
    }
    this.send({ op: 'hud', call: name, args });
    return true;
  }

  facade(owner) {
    const hud = this;
    return Object.freeze({
      // The game's own conversations; resource dialogues (Dialogue) are not exposed yet.
      inConversation() {
        return hud.gameDialogue;
      },
      showNotification(message) {
        return hud.call('showNotification', [text(message, 'message')]);
      },
      showBanner(message, durationMs, priority) {
        const duration = integer(durationMs, 'durationMs', 3000);
        const order = integer(priority, 'priority', 0);
        // The movie's ShowInfoText(Text, Priority, Duration, Background).
        return hud.call('showBanner', [text(message, 'message'), order, duration, false]);
      },
      hideBanner() {
        return hud.call('hideBanner', []);
      },
      // Where a part of the game's HUD is on the screen: { x, y, width, height } in pixels, or null.
      rect(part) {
        return hudRect(part, hud.ask);
      },
      // Whether the game draws a part of its HUD now: 'hud', 'vitals', 'compass' or
      // 'photoMode'.
      isShown(part) {
        return hud.isShown(part);
      },
      notifyPerkUse(iconName, name) {
        return hud.call('notifyPerkUse', [text(iconName, 'iconName'), text(name, 'name')]);
      },
      notifyPerk(iconName, name) {
        return hud.call('notifyPerk', [text(iconName, 'iconName'), text(name, 'name')]);
      },
      notifyCombo(iconName, name) {
        return hud.call('notifyCombo', [text(iconName, 'iconName'), text(name, 'name')]);
      },
      notifyReputation(eventId, message) {
        const id = integer(eventId, 'eventId', undefined);
        return hud.call('notifyReputation', [id, text(message, 'message')]);
      },
      notifyEventResult(type, result, name) {
        const kind = integer(type, 'type', undefined);
        return hud.call('notifyEventResult', [kind, text(result, 'result'), text(name, 'name')]);
      },
      notifyXp(stat, statName, type) {
        const name = text(stat, 'stat');
        const bar = integer(type, 'type', xpGainType(name));
        return hud.call('notifyXp', [name, text(statName, 'statName'), bar]);
      },
      showTutorial(name) {
        return hud.call('showTutorial', [text(name, 'name')]);
      },
      hideTutorial(name) {
        return hud.call('hideTutorial', [text(name, 'name')]);
      },
      closeTutorial() {
        return hud.call('closeTutorial', []);
      },
      hideCodexHint() {
        return hud.call('hideCodexHint', []);
      },
      clearNotifications() {
        return hud.call('clearNotifications', []);
      },
      // The game's shooting contest table, bottom left: names and arrows left of the player and
      // up to two opponents (the movie's ShowShootingContestTable).
      showShootingContest(table) {
        const { player, opponents } = contestTable(table, ['name', 'arrows']);
        const targetVisible = table.targetVisible ?? true;
        if (typeof targetVisible !== 'boolean') {
          throw new TypeError('Hud: targetVisible must be a boolean');
        }
        return hud.call('showShootingContest', [
          player.name,
          opponents[0].name,
          opponents[1].name,
          player.arrows,
          opponents[0].arrows,
          opponents[1].arrows,
          targetVisible,
        ]);
      },
      // Its arrows left and points (UpdateShootingContestTable).
      updateShootingContest(table) {
        const { player, opponents } = contestTable(table, ['arrows', 'points']);
        return hud.call('updateShootingContest', [
          player.arrows,
          opponents[0].arrows,
          opponents[1].arrows,
          player.points,
          opponents[0].points,
          opponents[1].points,
        ]);
      },
      hideShootingContest() {
        return hud.call('hideShootingContest', []);
      },
      // Where the arrow struck the target on the table's target picture (ShowShootingHit).
      showShootingHit(x, y) {
        return hud.call('showShootingHit', [targetSpot(x, 'x'), targetSpot(y, 'y')]);
      },
      // The game's horse race table: the player's and one opponent's score, and the track's name.
      showHorseContest(table) {
        if (!table || typeof table !== 'object') {
          throw new TypeError('Hud: the horse contest table must be an object');
        }
        const player = contestant(table.player, 'player', ['name', 'score']);
        const opponent = contestant(table.opponent ?? {}, 'opponent', ['name', 'score']);
        return hud.call('showHorseContest', [
          player.name,
          opponent.name,
          player.score,
          opponent.score,
          text(table.track ?? '', 'track'),
        ]);
      },
      updateHorseContest(playerScore) {
        return hud.call('updateHorseContest', [integer(playerScore, 'playerScore', undefined)]);
      },
      hideHorseContest() {
        return hud.call('hideHorseContest', []);
      },
      // visible: true, false, or 'rangedOnly' (shown only while the local player aims a bow, a
      // crossbow or a gun, or works a siege engine).
      setHudPart(name, visible) {
        if (typeof visible !== 'boolean' && visible !== 'rangedOnly') {
          throw new TypeError("Hud: visible must be a boolean or 'rangedOnly'");
        }
        const mode = visible === 'rangedOnly' ? visible : visible ? 'shown' : 'hidden';
        hud.setPartMode(owner, element(name), mode);
        return true;
      },
      hudPartShown(name) {
        return hud.partShown(element(name));
      },
      setInnerVoice(enabled) {
        if (typeof enabled !== 'boolean') {
          throw new TypeError('Hud: enabled must be a boolean');
        }
        hud.setMonologue(enabled);
      },
      innerVoiceOn() {
        return hud.monologue;
      },
      // Whether the story cutscenes quests queue play (suppressed by default, again for each
      // session; storyCutsceneSuppressed reports each one kept from playing).
      setCutscenes(enabled) {
        if (typeof enabled !== 'boolean') {
          throw new TypeError('Hud: enabled must be a boolean');
        }
        hud.setStoryCutscenes(enabled);
      },
      cutscenesOn() {
        return hud.storyCutscenes;
      },
      // Whether the game's own "increased" notices with the XP bar show when a stat or skill
      // gains XP or a level (off by default, again for each session; notifyXp always shows).
      setXpNotices(enabled) {
        if (typeof enabled !== 'boolean') {
          throw new TypeError('Hud: enabled must be a boolean');
        }
        hud.setXpNotices(enabled);
      },
      xpNoticesOn() {
        return hud.xpNotices;
      },
      // How close (metres) a person the player looks at must be for the HUD's corner to name
      // them; null for the game's own reach (again for each session). Their prompts stay.
      setNpcNameRange(range) {
        if (range !== null && (typeof range !== 'number' || !(range >= 0.5 && range <= 50))) {
          throw new TypeError('Hud.setNpcNameRange: range must be 0.5 to 50 metres, or null');
        }
        hud.setNpcNameRange(range);
      },
      npcNameRange() {
        return hud.npcNameRange;
      },
      // Whether the horse inspect screen shows the player's own horse beside the one looked at
      // (KCDS addition; on by default, again for each session).
      setHorseCompare(enabled) {
        if (typeof enabled !== 'boolean') {
          throw new TypeError('Hud: enabled must be a boolean');
        }
        hud.setHorseCompare(enabled);
      },
      isHorseCompare() {
        return hud.horseCompare;
      },
      // The inventory's character panel (KCDS addition): { hide, set } hides the game's stats
      // named in hide and shows { stat, label, value, icon } in a stat's place; null brings the
      // game's own panel back. Again the game's own for each session.
      setCharacterStats(rows) {
        const checked = characterStatsOf(rows);
        const sent = characterStatsMessage(checked, (path) => {
          if (!hud.shipImage) {
            throw new Error('Hud.setCharacterStats: shipped icons are not available here');
          }
          return hud.shipImage(owner, path);
        });
        hud.setCharacterStats(checked, sent);
      },
      characterStats() {
        return hud.characterStats === null ? null : JSON.parse(JSON.stringify(hud.characterStats));
      },
      effectList() {
        return hud.screen.list();
      },
      startEffect(effect, params, options) {
        return hud.screen.add(owner, effect, params, options);
      },
      changeEffect(handle, params, options) {
        return hud.screen.change(owner, handle, params, options);
      },
      endEffect(handle, options) {
        return hud.screen.remove(owner, handle, options);
      },
      endAllEffects() {
        return hud.screen.removeAll(owner);
      },
      effectRunning(handle) {
        return hud.screen.isActive(handle);
      },
      worldToScreen(point) {
        return hud.worldToScreen(point);
      },
    });
  }
}

module.exports = { ResourceHud, project, HUD_ELEMENTS: ELEMENTS, HUD_SHOWN_PARTS: SHOWN_PARTS };
