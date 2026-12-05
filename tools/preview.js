// Renders the menu on the PC, using the real strings, artwork and FabGL fonts.
// It mirrors the layout of main/ui.cpp; it is a simulation, not a hardware capture.
// Needs out/assets (make_assets.js) and components/fabgl. Output: out/preview/*.png
const fs = require('fs');
const path = require('path');
const { chromium } = require('playwright');
const ROOT = path.join(__dirname, '..');
const read = p => fs.readFileSync(path.join(ROOT, p));
// the version the screens show: version.txt, or PREVIEW_VERSION (README screenshots of a release)
const VERSION = process.env.PREVIEW_VERSION || read('version.txt').toString().trim();

const LANGS = ['en', 'es', 'pt', 'it', 'fr'];
const i18n = read('main/i18n.h').toString();
const names = i18n.match(/enum Str \{([\s\S]*?)S_COUNT/)[1].match(/S_\w+/g);
const table = i18n.slice(i18n.indexOf('STRINGS['));
const rows = [...table.matchAll(/^\s*\{ ((?:"[^"]*",?\s*)+)\},/gm)].map(m => [...m[1].matchAll(/"([^"]*)"/g)].map(s => s[1]));
const STR = Object.fromEntries(names.map((n, i) => [n, rows[i]]));
// strings of the WiFi mode
const netI18n = read('main/net/net_i18n.h').toString();
const netNames = netI18n.match(/enum NStr \{([\s\S]*?)N_COUNT/)[1].match(/N_\w+/g);
const netRows = [...netI18n.slice(netI18n.indexOf('NSTRINGS[')).matchAll(/^\s*\{ ((?:"[^"]*",?\s*)+)\},/gm)]
  .map(m => [...m[1].matchAll(/"([^"]*)"/g)].map(s => s[1]));
netNames.forEach((n, i) => { STR[n] = netRows[i]; });

function font(name, w, h) {
  const src = read(`components/fabgl/src/fonts/${name}.h`).toString();
  const body = src.match(/_DATA\[\] = \{([\s\S]*?)\};/)[1].replace(/\/\/.*$/gm, '');
  return { w, h, data: body.match(/0x[0-9a-f]+/gi).map(Number) };
}
const BIG = font('font_8x13', 8, 13), SMALL = font('font_6x10', 6, 10);
function img(name) {
  const b = read(`out/assets/${name}.img`);
  return { w: b.readUInt16LE(4), h: b.readUInt16LE(6), data: b.subarray(8) };
}

const BLACK = [0,0,0], WHITE = [255,255,255], GREY = [170,170,170], DARK = [0,0,85], CYAN = [0,255,255],
      AMBER = [255,170,0], RED = [255,0,0], YELLOW = [255,255,0], GREEN = [0,255,0], DIM = [85,85,85];

function screen(lang) {
  const px = Buffer.alloc(320 * 240 * 3);
  const set = (x, y, c) => { if (x >= 0 && x < 320 && y >= 0 && y < 240) px.set(c, (y * 320 + x) * 3); };
  const fill = (x, y, w, h, c) => { for (let j = 0; j < h; j++) for (let i = 0; i < w; i++) set(x + i, y + j, c); };
  const box = (x, y, w, h, f, b, t = 1) => { fill(x, y, w, h, b); fill(x + t, y + t, w - 2 * t, h - 2 * t, f); };
  const text = (x, y, s, c, small) => {
    const f = small ? SMALL : BIG;
    [...s].forEach((ch, n) => {
      const code = ch.charCodeAt(0);
      for (let j = 0; j < f.h; j++) for (let i = 0; i < f.w; i++)
        if (f.data[code * f.h + j] & (0x80 >> i)) set(x + n * f.w + i, y + j, c);
    });
  };
  const centered = (cx, y, s, c, small) => text(cx - Math.floor(s.length * (small ? 6 : 8) / 2), y, s, c, small);
  const image = (x, y, m) => {
    for (let j = 0; j < m.h; j++) for (let i = 0; i < m.w; i++) {
      const p = m.data[j * m.w + i];
      if (p >> 6) set(x + i, y + j, [(p & 3) * 85, (p >> 2 & 3) * 85, (p >> 4 & 3) * 85]);
    }
  };
  const tri = (cx, cy, dir, c) => {
    for (let i = 0; i < 5; i++) {
      const o = (dir === 0 || dir === 2) ? i - 2 : 2 - i;
      if (dir < 2) fill(cx + o, cy - i, 1, 2 * i + 1, c); else fill(cx - i, cy + o, 2 * i + 1, 1, c);
    }
  };
  const tr = s => STR[s][LANGS.indexOf(lang)];
  return { px, fill, box, text, centered, image, tri, tr, lang };
}

// Same version rules as main/catalog.cpp
const numbers = s => { const m = s.match(/^\d+(\.\d+)*/); return m ? m[0].split('.').map(Number) : []; };
function parseVersion(v) {
  const s = v.toLowerCase();
  const k = { release: numbers(s), pre: [], stage: 4, hotfix: Number((s.match(/hotfix(\d+)/) || [])[1] || 0) };
  const tags = ['alpha', 'beta', 'pr', 'rc'];
  for (let i = 0; i < 4; i++) {
    const p = s.indexOf(tags[i]);
    if (p >= 0) { k.stage = i; k.pre = numbers(s.slice(p + tags[i].length)); break; }
  }
  return k;
}
const cmpList = (a, b) => { for (let i = 0; i < Math.min(a.length, b.length); i++) if (a[i] !== b[i]) return a[i] - b[i]; return a.length - b.length; };
function newerFirst(a, b) {
  const x = parseVersion(a), y = parseVersion(b);
  return cmpList(y.release, x.release) || y.stage - x.stage || cmpList(y.pre, x.pre) || y.hotfix - x.hotfix ||
         a.length - b.length || (a < b ? -1 : 1);
}

const SAMPLE = {   // file names used for the preview
  espectrum: `1.0beta1 1.0beta2 1.0beta3 1.0beta4 1.0beta5.1 1.0beta5.2 1.0beta5.3 1.0beta5 1.0rc1 1.0rc1.hotfix1.villena
    1.0rc1.villena 1.0rc2 1.0rc3 1.3.pr3 1.3.pr6 1.4.pr1 1.5.pr1 1.5.pr2 1.5.pr3 1.5.pr4 1.5.rc1 1.5.rc2.1 1.5.rc3 1.5.rc4
    1.5.rc5 1.5.rc6 1.0 1.1 1.2 1.3.2 1.4.11`.split(/\s+/),
  cpcesp: ['0.84', '0.84.1 alpha', '0.85', '0.85.pr1', '0.85.pr2', '0.85.pr3', '0.86.pr1', '0.90.pr1.1', '0.90.pr1.2',
    '0.90.pr1', '0.90.pr2', '0.90.pr3', '0.90.pr4', '0.90.pr5', '0.90.pr8', '0.90.pr9'],
  mspx: ['0.1.alpha', '0.27.683.1.alpha', '0.27.683.alpha'],
};
const SYSTEM = { espectrum: 'ZX Spectrum', cpcesp: 'Amstrad CPC', mspx: 'MSX' };
// releases published up to 1.0 need SPIFFS (checked with tools/check_firmware.py)
const incompatible = (key, v) => key === 'espectrum' && /^1\.0($|beta|rc)/.test(v);
const LIST = Object.keys(SAMPLE).map(key => ({ key, system: SYSTEM[key], versions: [...SAMPLE[key]].sort(newerFirst) }));
const index = (n, v) => { const i = LIST[n].versions.indexOf(v); if (i < 0) throw new Error(v); return i; };

// fingerprint marks of Ui::icon
function icon(s, x, y, mark, c) {
  if (mark === 'ok' || mark === 'known') [[0,4],[1,5],[2,6],[3,5],[4,4],[5,3],[6,2],[7,1]].forEach(([i, j]) => s.fill(x + i, y + j, 1, 2, c));
  else if (mark === 'bad') for (let i = 0; i < 7; i++) { s.fill(x + i, y + i, 2, 1, c); s.fill(x + 6 - i, y + i, 2, 1, c); }
  else for (let i = 0; i < 3; i++) s.fill(x + i * 3, y + 6, 1, 1, c);
}

function menu(s, { sel, ver, loaded, countdown, video = 'VGA 400x300 60Hz', board = 'TTGO VGA32', check, keyboard = false, pads = 0, keys = 'kbd', filter, bt = 0, btConnected = 0 }) {
  [RED, YELLOW, GREEN, CYAN].forEach((c, i) => s.fill(0, i * 2, 320, 2, c));
  const logo = img('logo');
  s.image(Math.floor((320 - logo.w) / 2), 14, logo);
  s.centered(160, 48, s.tr('S_SELECT'), GREY);
  LIST.forEach((e, n) => {
    const x = 6 + n * 104, on = n === sel, art = img(e.key), nv = e.versions.length;
    s.box(x, 66, 100, 80, on ? DARK : BLACK, on ? CYAN : DIM, on ? 3 : 1);
    s.image(x + Math.floor((100 - art.w) / 2), 72 + Math.floor((32 - art.h) / 2), art);
    s.centered(x + 50, 112, e.system, on ? WHITE : GREY, true);
    s.centered(x + 50, 128, s.tr(nv === 1 ? 'S_VERSIONS_ONE' : 'S_VERSIONS_MANY').replace('%d', nv), on ? CYAN : GREY, true);
  });
  const e = LIST[sel];
  s.box(4, 151, 312, 34, BLACK, AMBER);
  if (e.versions.length > 1) { s.tri(14, 162, 2, AMBER); s.tri(14, 174, 3, AMBER); }
  // Ui::positionBar: where the version is among them
  if (e.versions.length > 1) {
    const thumb = Math.max(3, Math.floor(27 / e.versions.length)), top = 155 + Math.floor((27 - thumb) * ver / (e.versions.length - 1));
    s.fill(307, 155, 3, 27, DIM); s.fill(307, top, 3, thumb, AMBER);
  }
  s.centered(160, 155, `${s.tr('S_VERSION')}: ${e.versions[ver]}`, WHITE);
  const v = e.versions[ver], bad = incompatible(e.key, v), isLoaded = loaded === `${e.key}-${v}`;
  const kind = s.tr(bad ? 'S_INCOMPATIBLE' : ['S_STAGE_ALPHA', 'S_STAGE_BETA', 'S_STAGE_PRERELEASE', 'S_STAGE_RC', 'S_STAGE_STABLE'][parseVersion(v).stage]);
  // second line, as Ui::menu: position, kind, loaded, fingerprint mark (8x8 tick, cross or dots)
  const pieces = [[`${ver + 1}/${e.versions.length}`, GREY], [kind, bad ? RED : GREY]];
  if (isLoaded) pieces.push([s.tr('S_LOADED'), GREEN]);
  if (check) pieces.push(['  ', check === 'ok' ? GREEN : check === 'known' ? AMBER : check === 'bad' ? RED : GREY, check]);
  const length = pieces.reduce((n, p, i) => n + p[0].length + (i ? 5 : 0), 0);
  let x = 22 + Math.floor((47 - length) / 2) * 6;
  pieces.forEach(([t, c, mark], i) => {
    if (i) { s.text(x, 171, '  -  ', GREY, true); x += 30; }
    if (mark) icon(s, x + 2, 172, mark, c); else s.text(x, 171, t, c, true);
    x += t.length * 6;
  });
  footer(s, { layout: 'A', keys, board, video, keyboard, pads, bt, btConnected, filter, countdown });
}
const panel = s => s.box(20, 70, 280, 110, BLACK, CYAN, 2);
function ask(s, from) {
  panel(s); s.centered(160, 96, s.tr('S_COPY_Q').replace('%s', from.slice(0, 18)), WHITE, true);
  s.centered(160, 142, s.tr('S_YES_NO'), AMBER);
}
function keepMode(s) {
  panel(s); s.centered(160, 92, s.tr('S_KEEP_MODE'), WHITE); s.centered(160, 118, 'CRT 384x288 50Hz', CYAN);
  s.centered(160, 142, s.tr('S_YES_NO'), AMBER); s.centered(160, 163, '8 s', GREY, true);
}

function help(s, pads = false) {
  s.fill(0, 0, 320, 240, BLACK);
  s.centered(160, 10, s.tr('S_KEYS'), AMBER);
  const keys = ['', '', 'PgUp PgDn', 'Home End', 'ENTER', 'DEL', 'F', 'Ctrl+Alt+Del', 'V', 'O', 'C', 'W', 'B'];
  const names = ['EMULATOR', 'VERSION', 'JUMP', 'ENDS', 'BOOT', 'RESET', 'FILTER', 'RESTART', 'VIDEO', 'OPTIONS', 'CREDITS', 'WIFI', 'BLUETOOTH'];
  keys.forEach((k, i) => {
    const y = 28 + i * 14;
    if (i < 2) { s.tri(20, y + 5, i === 0 ? 0 : 2, CYAN); s.tri(32, y + 5, i === 0 ? 1 : 3, CYAN); }
    else s.text(16, y, k, CYAN, true);
    s.text(96, y, s.tr(`S_H_${names[i]}`), WHITE, true);
  });
  if (pads) {  // Ui::padMark and the column of joystick buttons
    s.fill(298, 11, 3, 2, CYAN); s.fill(299, 13, 1, 4, GREY); s.fill(296, 17, 7, 3, CYAN); s.fill(301, 16, 1, 1, RED);
    s.tri(290, 33, 0, AMBER); s.tri(302, 33, 1, AMBER); s.tri(290, 47, 2, AMBER); s.tri(302, 47, 3, AMBER);
    [[4, 'A'], [9, 'START'], [11, 'MODE']].forEach(([r, b]) => s.text(310 - b.length * 6, 28 + r * 14, b, AMBER, true));
  }
  s.centered(160, 212, s.tr('S_H_CLOSE'), GREY, true);
}

function scan(s) {
  s.fill(0, 0, 320, 240, BLACK);
  s.box(0, 0, 320, 240, BLACK, WHITE, 2);
  const logo = img('logo');
  s.image(Math.floor((320 - logo.w) / 2), 16, logo);
  s.centered(160, 62, s.tr('S_SCAN_TITLE'), GREY, true);
  s.centered(160, 100, 'VGA 720x576 50Hz', CYAN);
  s.centered(160, 120, '4+W', GREY, true);
  const t = s.tr('S_SCAN_PRESS');
  s.centered(160, 150, t, YELLOW, t.length > 33);
  s.centered(160, 186, s.tr('S_SCAN_NEXT').replace('%d', 2), GREY, true);
}

const versionLabel = s => {
  const v = 'v' + VERSION;
  s.text(318 - v.length * 6, 229, v, GREY, true);
};
const checkbox = (s, x, y, on) => { s.box(x, y, 10, 10, BLACK, WHITE); if (on) s.fill(x + 2, y + 2, 6, 6, GREEN); };

// options screen (O), as Ui::options
// options (O), as Ui::options; values: [verify, sync, log, prereleases, autoboot, scan seconds, centre x, centre y]
// values: verify, video sync, joystick sync, log, prereleases, autoboot s, screen saver min, scan s,
// center x, center y (as Ui::options)
function options(s, sel, values, crt = false) {
  s.fill(0, 0, 320, 240, BLACK);
  s.centered(160, 10, s.tr('S_OPTIONS'), AMBER);
  const NAMES = { en: 'English', es: 'Español', pt: 'Português', it: 'Italiano', fr: 'Français' };
  const checks = ['S_OPT_VERIFY', 'S_OPT_SYNC', 'S_OPT_JOYSYNC', 'S_OPT_LOG', 'S_OPT_PRERELEASES'];
  const named = ['S_OPT_AUTOBOOT', 'S_OPT_SAVER', 'S_OPT_SCAN', 'S_OPT_CENTER_X', 'S_OPT_CENTER_Y'];
  for (let i = 0; i < 12; i++) {
    const y = 30 + i * 15, usable = crt || i < 9 || i === 11;
    if (i === sel) s.box(12, y - 4, 296, 16, DARK, CYAN);
    let v;
    if (i === 11) {  // Bluetooth controllers: their own screen
      s.text(26, y + 1, s.tr('S_H_BLUETOOTH'), WHITE, true);
      s.tri(294, y + 5, 1, CYAN);
      continue;
    }
    if (i === 0) {
      s.image(24, y - 3, img(`flag_${s.lang}`));
      s.text(56, y + 1, s.tr('S_OPT_LANGUAGE'), WHITE, true);
      v = NAMES[s.lang];
    } else if (i <= 5) {
      checkbox(s, 26, y, values[i - 1]);
      s.text(44, y + 1, s.tr(checks[i - 1]), values[i - 1] ? WHITE : GREY, true);
      continue;
    } else {
      s.text(26, y + 1, s.tr(named[i - 6]), usable ? WHITE : GREY, true);
      const n = values[i - 1];
      v = i === 6 ? (n ? n + ' s' : s.tr('S_OFF')) : i === 7 ? (n ? s.tr('S_MINUTES').replace('%d', n) : s.tr('S_OFF'))
        : i === 8 ? n + ' s' : (n >= 0 ? '+' : '') + n;
    }
    v = `< ${v} >`;
    s.text(300 - v.length * 6, y + 1, v, usable ? CYAN : GREY, true);
  }
  s.centered(160, 212, s.tr('S_OPT_HELP'), GREY, true);
  versionLabel(s);
}

// Bluetooth controllers (B), as Ui::bluetooth. pads: [name, seat (-1 not connected, 2 keyboard),
// keyboard, battery or -1]; left: seconds of pairing
function bluetooth(s, { on = true, share = true, pads = [], sel = 0, left = 0, state } = {}) {
  s.fill(0, 0, 320, 240, BLACK);
  s.centered(160, 10, s.tr('S_H_BLUETOOTH'), AMBER);
  s.text(26, 92, s.tr('S_BT_PAIRED'), CYAN, true);
  if (!pads.length) s.text(44, 113, s.tr('S_BT_NONE'), GREY, true);
  const rowY = i => i < 3 ? 34 + i * 16 : 112 + (i - 3) * 16, usable = on && state !== 'S_BT_NO_PSRAM';
  for (let i = 0; i < 3 + pads.length; i++) {
    const y = rowY(i);
    if (i === sel) s.box(12, y - 4, 296, 16, DARK, CYAN);
    if (i === 0) {
      checkbox(s, 26, y, usable);
      s.text(44, y + 1, 'Bluetooth', usable ? WHITE : GREY, true);
    } else if (i === 1) {
      checkbox(s, 26, y, usable && share);
      s.text(44, y + 1, s.tr('S_BT_SHARE'), usable && share ? WHITE : GREY, true);
    } else if (i === 2) {
      s.text(44, y + 1, s.tr('S_BT_PAIR'), usable && !state ? WHITE : GREY, true);
      if (left) s.text(300 - `${left} s`.length * 6, y + 1, `${left} s`, AMBER, true);
    } else {
      const [name, seat, kbd, bat] = pads[i - 3], live = seat >= 0;
      if (kbd) kbdMark(s, 26, y + 1); else padMark(s, 28, y);
      s.text(44, y + 1, name, live ? WHITE : GREY, true);
      const t = !live ? s.tr('S_BT_NOT_CONNECTED') : seat === 2 ? s.tr('S_BT_CONNECTED') : `${s.tr('S_BT_CONNECTED')} (${seat + 1})`;
      let tx = 300 - t.length * 6;
      if (live && bat >= 0) { tx -= 16; battery(s, 289, y + 1, bat); }
      s.text(tx, y + 1, t, live ? GREEN : GREY, true);
    }
  }
  if (state) s.centered(160, 190, s.tr(state), state === 'S_BT_FAILED' ? RED : AMBER, true);
  else if (left) s.centered(160, 190, s.tr('S_BT_PAIR_HINT'), AMBER, true);
  s.centered(160, 212, s.tr(sel >= 3 ? 'S_BT_HELP_FORGET' : 'S_BT_HELP'), GREY, true);
  versionLabel(s);
}

// list of video modes (V), as Ui::chooseVideo
function videoModes(s, sel, current, sync) {
  const MODES = [['1+Q', 'VGA 384x288 60Hz'], ['2+Q', 'VGA 400x300 60Hz'], ['3+Q', 'VGA 720x288 60Hz'],
                 ['1+W', 'VGA 384x288 50Hz'], ['2+W', 'VGA 400x300 50Hz'], ['3+W', 'VGA 720x288 50Hz'],
                 ['1+E 2+E', 'CRT 384x288 50Hz'], ['3+E', 'CRT 768x288 50Hz'], ['4+W', 'VGA 720x576 50Hz']];
  s.fill(0, 0, 320, 240, BLACK);
  s.centered(160, 14, s.tr('S_VIDEO_TITLE'), AMBER);
  MODES.forEach(([keys, name], i) => {
    const y = 36 + i * 15;
    if (i === sel) s.box(24, y - 2, 272, 14, DARK, CYAN);
    s.text(36, y, keys, i === sel ? CYAN : GREY, true);
    s.text(96, y, name, i === current ? GREEN : WHITE, true);
  });
  checkbox(s, 30, 178, sync);
  s.text(48, 179, s.tr('S_VIDEO_SYNC'), sync ? WHITE : GREY, true);
  s.centered(160, 198, s.tr('S_VIDEO_HELP'), GREY, true);
  s.centered(160, 212, s.tr('S_VIDEO_BOOTKEYS'), GREY, true);
  versionLabel(s);
}

// Screen::foot: Spectrum stripe, marks of keyboard and joysticks, board and version; video mode and site
// Screen::bluetoothMark, Screen::batteryMark, Screen::padMark, Screen::keyboardMark
function btRune(s, x, y, c) {
  [0x08, 0x0C, 0x2A, 0x1C, 0x08, 0x1C, 0x2A, 0x0C, 0x08].forEach((r, j) => { for (let i = 0; i < 7; i++) if (r >> (6 - i) & 1) s.fill(x + i, y + j, 1, 1, c); });
}
function battery(s, x, y, percent) {
  const c = percent <= 20 ? RED : percent <= 40 ? AMBER : GREEN;
  s.box(x, y, 10, 6, BLACK, GREY); s.fill(x + 10, y + 2, 1, 2, GREY);
  const w = Math.floor((percent * 8 + 50) / 100);
  if (w > 0) s.fill(x + 1, y + 1, w, 4, c);
}
function padMark(s, x, y) { s.fill(x + 2, y, 3, 2, CYAN); s.fill(x + 3, y + 2, 1, 4, GREY); s.fill(x, y + 6, 7, 3, CYAN); s.fill(x + 5, y + 5, 1, 1, RED); }
function kbdMark(s, x, y) {
  s.box(x, y, 12, 7, BLACK, CYAN);
  for (let r = 0; r < 2; r++) for (let k = 0; k < 4; k++) s.fill(x + 2 + k * 2 + r, y + 2 + r * 2, 1, 1, GREY);
  s.fill(x + 3, y + 5, 6, 1, GREY);
}

// bt: 0 none, 1 on, 2 pairing; btConnected: devices connected
function foot(s, { board = 'TTGO VGA32', video = 'VGA 400x300 60Hz', keyboard = false, pads = 0, bt = 0, btConnected = 0 } = {}) {
  s.fill(0, 214, 320, 26, BLACK);
  [RED, YELLOW, GREEN, CYAN].forEach((c, i) => s.fill(0, 214 + i, 320, 1, c));
  // foot: marks right-aligned before the board, which starts at x 38 on both lines
  let mx = 34;
  for (let p = 0; p < pads; p++) {
    mx -= 7;
    s.fill(mx + 2, 220, 3, 2, CYAN); s.fill(mx + 3, 222, 1, 4, GREY); s.fill(mx, 226, 7, 3, CYAN); s.fill(mx + 5, 225, 1, 1, RED);
    mx -= 3;
  }
  if (keyboard) {
    mx -= 12;
    s.box(mx, 221, 12, 7, BLACK, CYAN);
    for (let r = 0; r < 2; r++) for (let k = 0; k < 4; k++) s.fill(mx + 2 + k * 2 + r, 223 + r * 2, 1, 1, GREY);
    s.fill(mx + 3, 226, 6, 1, GREY);
  }
  s.text(38, 220, board, WHITE, true);
  s.text(38, 230, video, GREY, true);
  const version = 'v' + VERSION;
  const vx = 318 - version.length * 6;
  s.text(vx, 220, version, GREY, true);
  if (bt) {
    const c = bt === 2 ? AMBER : btConnected ? CYAN : GREY, x = vx - 6 - (btConnected ? 7 : 0) - 7;
    btRune(s, x, 219, c);
    if (btConnected) s.text(x + 9, 220, String(btConnected), c, true);
  }
  s.text(318 - 19 * 6, 230, 'retroespmachine.com', CYAN, true);
}

// WiFi mode, mirrors main/net/netui.cpp
function netFrame(s) {
  [RED, YELLOW, GREEN, CYAN].forEach((c, i) => s.fill(0, i * 2, 320, 2, c));
  const logo = img('logo');
  s.image(Math.floor((320 - logo.w) / 2), 14, logo);
  s.centered(160, 48, s.tr('N_TITLE'), AMBER);
  foot(s, { keyboard: true });
}
// NetUi::searching: the steps of a search on GitHub
function searching(s, steps) {
  netFrame(s);
  s.fill(0, 48, 320, 13, BLACK);
  s.centered(160, 48, s.tr('N_SEARCHING'), AMBER);
  s.box(20, 64, 280, 148, BLACK, [85, 85, 85]);
  const TITLE = { clock: s.tr('N_SCAN_CLOCK'), loader: 'Loader', espectrum: 'ESPectrum', cpcesp: 'CPCESP', mspx: 'MSPX' };
  steps.forEach(([what, repo, text, color], i) => {
    const y = 70 + i * 29;
    s.text(30, y, TITLE[what], WHITE);
    s.text(286 - text.length * 8, y, text, color);
    s.text(30, y + 14, repo, GREY, true);
  });
}

// a download from the versions screen: NetUi::message, then NetUi::transfer
function download(s, name, percent, line) {
  netFrame(s);
  s.centered(160, 110, s.tr('N_DOWNLOADING').replace('%s', name), WHITE);
  s.box(40, 140, 240, 12, BLACK, WHITE);
  s.fill(42, 142, Math.floor(236 * percent / 100), 8, GREEN);
  s.centered(160, 158, line, GREY);
}

function wifi(s, { ssid, ip, host = 'retroespmachine', receiving, percent, events = [] }) {
  netFrame(s);
  s.centered(160, 203, s.tr('N_HELP'), GREY, true);
  s.centered(160, 68, s.tr('N_CONNECTED').replace('%s', ssid), GREEN, true);
  s.centered(160, 98, s.tr('N_OPEN_BROWSER'), GREY, true);
  s.centered(160, 112, `http://${host}.local`, CYAN);
  s.centered(160, 128, `http://${ip}`, WHITE);
  if (receiving) {
    s.centered(160, 150, s.tr('N_RECEIVING').replace('%s', receiving), WHITE, true);
    s.box(40, 163, 240, 8, BLACK, WHITE);
    s.fill(41, 164, Math.floor(238 * percent / 100), 6, GREEN);
  }
  events.slice(-3).forEach(([what, name], i, a) => {
    const c = what === 'N_REJECTED' ? RED : i === a.length - 1 ? GREEN : GREY;
    s.centered(160, 172 + (i + 3 - a.length) * 10, s.tr(what).replace('%s', name), c, true);
  });
}
function networks(s, list, sel, current) {
  s.fill(0, 0, 320, 240, BLACK);
  s.centered(160, 10, s.tr('N_NETWORKS'), AMBER);
  const rows = [...list, [s.tr('N_HIDDEN')], [s.tr('N_ACCESS_POINT')]];
  rows.forEach(([name, rssi, open], i) => {
    const y = 46 + i * 16, on = i === sel;
    if (on) s.box(12, y - 3, 296, 15, DARK, CYAN);
    if (i >= list.length) { s.text(24, y, name, CYAN, true); return; }
    s.text(24, y, name, name === current ? GREEN : on ? WHITE : GREY, true);
    const bars = rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1;
    for (let b = 0; b < 4; b++) s.fill(268 + b * 5, y + 8 - b * 2, 3, 2 + b * 2, b < bars ? WHITE : DIM);
    if (!open) { s.fill(254, y + 3, 7, 6, AMBER); s.box(255, y, 5, 4, on ? DARK : BLACK, AMBER); }
  });
  s.centered(160, 204, s.tr('N_LIST_HELP'), GREY, true);
  foot(s, { keyboard: true });
}

// a step of the swap with its detail line and progress (Ui::step, Ui::progress)
function step(s, title, detail, percent) {
  panel(s);
  s.centered(160, 82, s.tr(title), WHITE, s.tr(title).length > 33);
  s.centered(160, 98, detail, CYAN, true);
  s.box(40, 124, 240, 18, BLACK, WHITE);
  s.fill(42, 126, Math.floor(236 * percent / 100), 14, GREEN);
  s.centered(160, 150, percent + '%', WHITE);
}

// Proposal for the foot of the menu: keys and functions in a grid above a Spectrum stripe, then the
// foot (marks of keyboard and joysticks, board, site, version; video mode and filter under them).
// layout 'A': keys in cyan; 'B': keys drawn as key caps. keys: 'kbd', 'zx' (membrane) or 'pad'.
function footer(s, { layout, keys, board, video, keyboard = false, pads = 0, bt = 0, btConnected = 0, filter, countdown }) {
  s.fill(0, 186, 320, 54, BLACK);
  if (countdown) {  // the auto boot countdown takes the place of "Select an emulator"
    s.fill(0, 46, 320, 15, BLACK);
    s.centered(160, 48, s.tr('S_AUTOBOOT').replace('%d', countdown), YELLOW);
  }
  const L = LANGS.indexOf(s.lang);
  const short = { vid: ['Video', 'Vídeo', 'Vídeo', 'Video', 'Vidéo'][L], wifi: 'WiFi', help: ['Help', 'Ayuda', 'Ajuda', 'Aiuto', 'Aide'][L],
                  filter: filter || s.tr('S_F_FILTER') };
  const label = { emu: s.tr('S_H_EMULATOR'), ver: s.tr('S_H_VERSION'), boot: s.tr('S_H_BOOT'), opt: s.tr('S_H_OPTIONS'), ...short };
  const enter = s.lang === 'fr' ? 'ENTRÉE' : 'ENTER';
  const key = { emu: '<>', ver: '^v', boot: keys === 'pad' ? 'A' : enter, vid: 'V', opt: keys === 'pad' ? 'START' : 'O',
                wifi: keys === 'pad' ? 'MODE' : 'W', help: keys === 'zx' ? 'EDIT' : 'F1', filter: 'F' };
  const cols = [['emu', 'vid'], ['ver', 'opt'], ['boot', 'wifi'], ['help', 'filter']];
  const cap = layout === 'B' ? 4 : 0;
  const kw = k => (key[k].length === 2 && /[<^]/.test(key[k][0]) ? 14 : key[k].length * 6) + cap;
  // the filter cell is as wide as its longest name (Ui::keysGrid): the grid does not move when it changes
  const filterNames = [label.filter, s.tr('S_F_FILTER'), s.tr('S_STAGE_STABLE'), 'RC', 'PR', s.tr('S_STAGE_BETA'), s.tr('S_STAGE_ALPHA')];
  const lw = x => x === 'filter' ? Math.max(...filterNames.map(n => n.length)) * 6 : label[x].length * 6;
  const widths = cols.map(c => { const k = Math.max(...c.map(kw)), l = Math.max(...c.map(lw)); return [k, l, k + 4 + l]; });
  const total = widths.reduce((n, w) => n + w[2], 0), gap = Math.floor((316 - total) / 3);
  let x = 2 + Math.floor((316 - total - 3 * gap) / 2);
  const rows = layout === 'B' ? [189, 201] : [190, 202];
  cols.forEach((c, ci) => {
    c.forEach((k, r) => {
      const y = rows[r], w = kw(k);
      let kx = x;
      if (cap) { s.box(x, y - 2, w, 12, DARK, DIM); kx += 2; }
      const color = cap ? WHITE : CYAN;
      if (k === 'emu') { s.tri(kx + 3, y + 4, 0, color); s.tri(kx + 11, y + 4, 1, color); }
      else if (k === 'ver') { s.tri(kx + 3, y + 4, 2, color); s.tri(kx + 11, y + 4, 3, color); }
      else s.text(kx, y, key[k], color, true);
      s.text(x + widths[ci][0] + 4, y, label[k], k === 'filter' && filter ? AMBER : GREY, true);
    });
    x += widths[ci][2] + gap;
  });
  foot(s, { board, video, keyboard, pads, bt, btConnected });
}

// Ui::message: the logo and one line (no card, no files)
function message(s, str) {
  const logo = img('logo');
  s.image(Math.floor((320 - logo.w) / 2), 14, logo);
  s.centered(160, 110, s.tr(str), WHITE, true);
  versionLabel(s);
}

// Ui::splash and Ui::splashRow: the start-up screen, rows done so far (value '' : still working)
function splash(s, rows) {
  const logo = img('logo'), DIMC = [85, 85, 85], stripes = [RED, YELLOW, GREEN, CYAN];
  stripes.forEach((c, i) => { s.fill(0, i * 2, 320, 2, c); s.fill(0, 216 + i * 2, 320, 2, stripes[3 - i]); });
  s.image(Math.floor((320 - logo.w) / 2), 14, logo);
  s.centered(160, 50, s.tr('S_SPLASH_TITLE'), AMBER);
  s.box(28, 72, 264, 130, BLACK, DIMC);
  rows.forEach(([label, value, color], row) => {
    const y = 82 + row * 22, name = s.tr(label), shown = value === '' ? '...' : value;
    const vx = 280 - shown.length * 8, dx = 40 + name.length * 8 + 8;
    s.text(40, y, name, WHITE);
    if (vx - 8 > dx) s.text(dx, y, '.'.repeat(Math.floor((vx - 8 - dx) / 8)), DIMC);
    s.text(vx, y, shown, value === '' ? AMBER : color || GREEN);
  });
  versionLabel(s);
}

// versions on GitHub (U key of the WiFi mode), as NetUi::chooseOffer
function versions(s, offers, sel) {
  s.fill(0, 0, 320, 240, BLACK);
  s.centered(160, 8, s.tr('N_VERSIONS'), AMBER);
  const STATE = { new: ['N_STATE_NEW', GREEN], on_card: ['N_STATE_ON_CARD', GREY], installed: ['N_STATE_INSTALLED', CYAN], older: ['N_STATE_OLDER', GREY] };
  offers.forEach(([title, version, state], i) => {
    const y = 44 + i * 15, on = i === sel;
    if (on) s.box(8, y - 3, 304, 14, DARK, CYAN);
    s.text(14, y, title, on ? WHITE : GREY, true);
    s.text(80, y, version, on ? WHITE : GREY, true);
    const [key, color] = STATE[state], st = s.tr(key);
    s.text(306 - st.length * 6, y, st, color, true);
  });
  s.centered(160, 204, s.tr('N_VERSIONS_HELP'), GREY, true);
  foot(s, { keyboard: true });
}

// the version of version.txt runs on the board; the next minor one is "new" on GitHub (as tools/web_preview.js)
const CUR = VERSION.replace(/-.*/, '');
const NEXT = CUR.replace(/^(\d+)\.(\d+)\..*/, (m, a, b) => `${a}.${Number(b) + 1}.0`);
const shots = [
  ['16-bluetooth-es', 'es', s => bluetooth(s, { pads: [['8BitDo SN30 Pro', 0, false, 80], ['Xbox Wireless Controller', -1, false, -1],
    ['Pro Controller', 1, false, 30], ['Logitech K380', 2, true, 10]], sel: 4 })],
  ['17-bluetooth-pairing-en', 'en', s => bluetooth(s, { pads: [['8BitDo SN30 Pro', 0, false, 100]], sel: 2, left: 47 })],
  ['20-foot-bluetooth-fr', 'fr', s => { menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: 'espectrum-1.4.11', keyboard: true, pads: 1 });
    foot(s, { board: 'TTGO VGA32', keyboard: true, pads: 1, bt: 1, btConnected: 2 }); }],
  ['21-foot-pairing-pt', 'pt', s => { menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: 'espectrum-1.4.11' });
    foot(s, { board: 'ESPectrum (PSRAM)', video: 'CRT 384x288 50Hz', bt: 2 }); }],
  ['18-bluetooth-no-psram-fr', 'fr', s => bluetooth(s, { state: 'S_BT_NO_PSRAM' })],
  ['19-options-bluetooth-it', 'it', s => options(s, 11, [false, true, true, false, false, 3, 5, 3, 0, 0])],
  ['7-help-en', 'en', help],
  ['15-marks-es', 'es', s => menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: 'espectrum-1.4.11', keyboard: true, pads: 2 })],
  ['14-help-pad-it', 'it', s => help(s, true)],
  ['12-searching-es', 'es', s => searching(s, [['clock', 'pool.ntp.org', 'OK', GREEN],
    ['loader', 'bmo00/loader-retroespmachine', '2 nuevas de 7', GREEN], ['espectrum', 'EremusOne/ESPectrum', 'recibiendo 46 KB', AMBER],
    ['cpcesp', 'EremusOne/CPCESP_alpha', 'en espera', GREY]])],
  ['13-download-es', 'es', s => download(s, 'ESPectrum.1.4.15.bin', 38, '620 KB / 1.5 MB   124 KB/s')],
  ['0-splash-es', 'es', s => splash(s, [['S_SPLASH_CARD', '16 GB'], ['S_SPLASH_BOARD', 'TTGO VGA32', CYAN],
    ['S_SPLASH_VIDEO', 'CRT 384x288 50Hz', CYAN], ['S_SPLASH_EMULATORS', '3'], ['S_SPLASH_VERSIONS', '54']])],
  ['0-splash-reading-fr', 'fr', s => splash(s, [['S_SPLASH_CARD', '16 GB'], ['S_SPLASH_BOARD', 'TTGO VGA32', CYAN],
    ['S_SPLASH_VIDEO', 'VGA 640x480 60Hz', CYAN], ['S_SPLASH_EMULATORS', '']])],
  ['readme-versions', 'en', s => versions(s, [['Loader', NEXT, 'new'], ['Loader', CUR, 'installed'],
    ['ESPectrum', '1.4.15', 'new'], ['ESPectrum', '1.4.11', 'on_card'], ['ESPectrum', '1.3.2', 'on_card'], ['CPCESP', '0.85', 'on_card'],
    ['CPCESP', '0.84.1', 'new']], 3)],
  ['10-flash-es', 'es', s => { menu(s, { sel: 1, ver: index(1, '0.90.pr9'), loaded: 'espectrum-1.4.11' }); step(s, 'S_FLASHING', 'CPCESP.0.90.pr4, desde all.zip', 47); }],
  ['readme-wifi', 'en', s => wifi(s, { ssid: 'Home', ip: '192.168.1.57', receiving: 'ESPectrum.1.5.bin', percent: 62,
                                       events: [['N_DELETED', 'ESPectrum.1.4.pr1.bin'], ['N_RECEIVED', 'CPCESP-1.0.zip']] })],
  ['readme-networks', 'en', s => networks(s, [['Home', -48, false], ['Home-5G', -61, false], ['Neighbours', -79, false],
                                              ['Cafe guests', -70, true]], 0, 'Home')],
  ['9-wifi-es', 'es', s => wifi(s, { ssid: 'Casa', ip: '192.168.1.57', events: [['N_RECEIVED', 'MSPX.0.28.alpha.bin']] })],
  ['readme-menu', 'en', s => menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: 'espectrum-1.4.11', countdown: 3, check: 'ok',
                                     keyboard: true, pads: 1, bt: 1, btConnected: 2 })],
  ['readme-bluetooth', 'en', s => bluetooth(s, { pads: [['8BitDo SN30 Pro', 0, false, 80], ['Xbox Wireless Controller', -1, false, -1],
    ['Pro Controller', 1, false, 30], ['Logitech K380', 2, true, 60]], sel: 3 })],
  ['readme-help', 'en', s => help(s, true)],
  ['readme-sd', 'en', s => message(s, 'S_INSERT_SD')],
  ['readme-options', 'en', s => options(s, 7, [false, true, true, false, false, 3, 5, 3, 0, 0])],
  ['readme-video', 'en', s => videoModes(s, 6, 1, true)],
  ['8-scan-es', 'es', scan],
  ['7-help-es', 'es', help],
  ['1-menu-es', 'es', s => menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: 'espectrum-1.4.11', countdown: 4 })],
  ['2-prerelease-en', 'en', s => menu(s, { sel: 1, ver: index(1, '0.90.pr9'), loaded: 'espectrum-1.4.11' })],
  ['3-incompatible-fr', 'fr', s => menu(s, { sel: 0, ver: index(0, '1.0rc1.hotfix1.villena'), loaded: '' })],
  ['4-copy-pt', 'pt', s => { menu(s, { sel: 2, ver: 0, loaded: 'mspx-0.1.alpha' }); ask(s, 'MSPX.0.1.alpha'); }],
  ['5-video-it', 'it', s => { menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: '' }); keepMode(s); }],
  ['6-crt-es', 'es', s => menu(s, { sel: 2, ver: 0, loaded: 'mspx-0.27.683.1.alpha', video: 'CRT 384x288 50Hz' })],
];
for (const e of LIST) console.log(e.key + ': ' + e.versions.join(' | '));

(async () => {
  const out = path.join(ROOT, 'out', 'preview');
  fs.mkdirSync(out, { recursive: true });
  const browser = await chromium.launch();
  const page = await browser.newPage();
  const all = [];
  // top: only the screen below that line (crops of the foot)
  const png = async (name, images, cols, scale, top = 0) => {
    const url = await page.evaluate(({ images, cols, scale, top }) => {
      const c = document.createElement('canvas'), gap = 8, W = 320 * scale, H = (240 - top) * scale;
      c.width = cols * W + (cols - 1) * gap; c.height = Math.ceil(images.length / cols) * (H + gap) - gap;
      const g = c.getContext('2d');
      g.fillStyle = '#777'; g.fillRect(0, 0, c.width, c.height);
      g.imageSmoothingEnabled = false;
      images.forEach((rgb, n) => {
        const t = document.createElement('canvas'); t.width = 320; t.height = 240;
        const d = new ImageData(320, 240);
        for (let i = 0; i < 76800; i++) d.data.set([rgb[i * 3], rgb[i * 3 + 1], rgb[i * 3 + 2], 255], i * 4);
        t.getContext('2d').putImageData(d, 0, 0);
        g.drawImage(t, 0, top, 320, 240 - top, (n % cols) * (W + gap), Math.floor(n / cols) * (H + gap), W, H);
      });
      return c.toDataURL();
    }, { images, cols, scale, top });
    fs.writeFileSync(path.join(out, `${name}.png`), Buffer.from(url.split(',')[1], 'base64'));
  };
  if (process.env.FOOTER) {
    for (const layout of ['A', 'B']) {
      const sheet = [];
      for (const lang of LANGS) {
        const configs = [
          { keys: 'kbd', board: 'TTGO VGA32', video: 'VGA 384x288 60Hz', keyboard: true, pads: 2, countdown: 3 },
          { keys: 'zx', board: 'ESPectrum+', video: 'CRT 384x288 50Hz', filter: 'S_STAGE_STABLE' },
          { keys: 'pad', board: 'Olimex SBC', video: 'VGA 720x576 50Hz', keyboard: true, pads: 1, filter: 'RC' },
        ];
        for (const c of configs) {
          const s = screen(lang);
          menu(s, { sel: 0, ver: index(0, '1.4.11'), loaded: 'espectrum-1.4.11', board: c.board, video: c.video });
          footer(s, { layout, ...c, filter: c.filter && (c.filter.startsWith('S_') ? s.tr(c.filter) : c.filter) });
          sheet.push([...s.px]);
        }
      }
      await png(`footer-${layout}`, sheet, 3, 2, 140);
      if (layout === 'A') await png('footer-A-full', sheet.slice(3, 6), 3, 2);  // Spanish, whole screen
    }
    await browser.close();
    return;
  }
  for (const [name, lang, draw] of shots) {
    const s = screen(lang); draw(s);
    all.push([...s.px]);
    await png(name, [all.at(-1)], 1, 3);
  }
  await png('all', all, 2, 2);
  await browser.close();
})().catch(e => { console.error(e.stack); process.exit(1); });
