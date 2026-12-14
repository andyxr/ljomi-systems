#!/usr/bin/env node
// Copies Tracker's panel geometry from its skin (design/tracker/Tracker.skin.json, edited in rack-skin-editor) into
// tools/tracker/layout.json, then runs gen_panel.mjs. Tracker's hand-written code places everything from layout.json,
// so this is how moves made in the skin editor reach the module.
//   node tools/tracker/skin_to_layout.mjs [--check] [--dry-run]
//   --check    exit 1 if layout.json is out of date with the skin (writes nothing)
//   --dry-run  print what would change, write nothing
//
// layout.json describes a regular grid (first lane + spacing, one x per column, one transport row), so the skin must
// be regular too: the tool stops and names the widget if a lane, column or row is out of line. Widget classes, label
// fonts/sizes/colours and the label text stay in code: differences there are reported as warnings to change by hand.
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { root } from './panel_model.mjs';

const args = process.argv.slice(2);
const check = args.includes('--check'), dry = args.includes('--dry-run') || check;
const skinPath = path.join(root, 'design/tracker/Tracker.skin.json');
const layoutPath = path.join(root, 'tools/tracker/layout.json');
const skin = JSON.parse(fs.readFileSync(skinPath, 'utf8'));
const old = JSON.parse(fs.readFileSync(layoutPath, 'utf8'));

const TOL = 0.005; // mm
const R = v => Math.round(v * 1000) / 1000;
const errors = [], warnings = [];
const W = skin.widgets;
const find = (type, id, index = 0) => {
  const w = W.find(w => w.type === type && w.id === id && (w.index ?? 0) === index);
  if (!w) throw new Error('skin has no ' + type + ' ' + id + '[' + index + ']');
  return w;
};
const expect = (w, what, got, want) => {
  if (Math.abs(got - want) > TOL) errors.push(w.type + ' ' + w.id + '[' + (w.index ?? 0) + '] ' + what + ' is ' + got + ', expected ' + R(want));
};

const NUM_LANES = 6, NUM_FX = 4;
const L = { ...old };

// Lanes: the LEN knobs define the rows.
L.LANE_Y0 = R(find('param', 'LEN', 0).y);
L.LANE_DY = R(find('param', 'LEN', 1).y - L.LANE_Y0);
const laneY = i => L.LANE_Y0 + i * L.LANE_DY;

// Lane screens.
const d0 = find('display', 'LANE', 0);
Object.assign(L, { DISP_X0: R(d0.x), DISP_W: R(d0.w), DISP_H: R(d0.h) });
// Effect jack/button pairs.
L.FX_JACK_X0 = R(find('input', 'FX', 0).x);
L.FX_DX = R(find('input', 'FX', 1).x - L.FX_JACK_X0);
L.FX_BTN_DX = R(find('param', 'FX', 0).x - L.FX_JACK_X0);
// One x per lane column.
const laneCols = { 'param:LEN': 'LEN_X', 'input:LEN': 'LEN_CV_X', 'param:LEVEL': 'LVL_X', 'input:LEVEL': 'LVL_CV_X',
  'param:MIX': 'MIX_X', 'input:MIX': 'MIX_CV_X', 'param:MUTE': 'MUTE_X', 'input:MUTE': 'MUTE_CV_X', 'output:L': 'OUTL_X', 'output:R': 'OUTR_X' };
for (const [k, key] of Object.entries(laneCols)) {
  const [type, id] = k.split(':');
  L[key] = R(find(type, id, 0).x);
}
// Transport row: the CLOCK jack defines it.
const trCols = { 'input:CLOCK': 'CLOCK_X', 'param:BPM': 'BPM_X', 'param:OFFSET': 'OFFSET_X', 'param:SYNC': 'SYNC_X',
  'param:PLAY': 'PLAY_BTN_X', 'input:PLAY': 'PLAY_IN_X', 'param:RESET': 'RESET_BTN_X', 'input:RESET': 'RESET_IN_X',
  'input:SEEK': 'SEEK_CV_X', 'input:SEEK_TRIG': 'SEEK_TRIG_X', 'output:POS': 'POS_X' };
L.TR_Y = R(find('input', 'CLOCK').y);
for (const [k, key] of Object.entries(trCols)) {
  const [type, id] = k.split(':');
  L[key] = R(find(type, id).x);
}
const td = find('display', 'TRANSPORT');
Object.assign(L, { TRD_X0: R(td.x), TRD_X1: R(td.x + td.w), TRD_Y0: R(td.y), TRD_H: R(td.h) });
L.W = R(skin.module.hp * 5.08);

// Every widget must sit where the regular layout puts it.
for (const w of W) {
  const i = w.index ?? 0, k = w.type + ':' + w.id;
  if (k === 'display:LANE') {
    expect(w, 'x', w.x, L.DISP_X0); expect(w, 'y', w.y, laneY(i) - L.DISP_H / 2);
    expect(w, 'width', w.w, L.DISP_W); expect(w, 'height', w.h, L.DISP_H);
  }
  else if (k === 'display:TRANSPORT') {}
  else if (w.id === 'FX') {
    const lane = Math.floor(i / NUM_FX), f = i % NUM_FX;
    expect(w, 'x', w.x, L.FX_JACK_X0 + f * L.FX_DX + (w.type === 'param' ? L.FX_BTN_DX : 0));
    expect(w, 'y', w.y, laneY(lane));
  }
  else if (laneCols[k]) { expect(w, 'x', w.x, L[laneCols[k]]); expect(w, 'y', w.y, laneY(i)); }
  else if (trCols[k]) expect(w, 'y', w.y, L.TR_Y);
  else errors.push('unknown widget ' + k + '[' + i + ']: Tracker has no place for it in layout.json');
}

// Label anchors: the code draws labels on these lines and computes the x of most of them from the controls.
const lab = t => skin.labels.find(l => l.text === t);
const anchor = (t, key, axis) => { const l = lab(t); if (l) L[key] = R(l[axis]); else warnings.push('no "' + t + '" label in the skin; ' + key + ' unchanged'); };
anchor('LEN', 'HDR_Y', 'y');
anchor('CLOCK', 'TR_LABEL_Y', 'y');
anchor('1', 'LANE_NUM_X', 'x');
anchor('LJOMI', 'FOOT_Y', 'y');
const title = skin.labels.find(l => /^T R A C K E R/.test(l.text));
if (title) L.TITLE_Y = R(title.y); else warnings.push('no title label in the skin; TITLE_Y unchanged');
if (skin.artwork && typeof skin.artwork.runtimeLabels === 'boolean') L.runtimeLabels = skin.artwork.runtimeLabels;

// Compare every skin label with what the code will draw from the new layout.
fs.mkdirSync(path.join(root, 'build'), { recursive: true });
fs.writeFileSync(path.join(root, 'build', '.skin_to_layout.json'), JSON.stringify(L));
process.env.TRACKER_LAYOUT = path.join(root, 'build', '.skin_to_layout.json');
const model = await import('./panel_model.mjs?layout=' + Date.now());
fs.unlinkSync(process.env.TRACKER_LAYOUT);
const colors = skin.theme?.colors || {};
const hex = c => (typeof c === 'string' && c.startsWith('@') ? colors[c.slice(1)] : c || '').toLowerCase();
const codeLabels = model.labels.map(l => ({ ...l, used: false }));
for (const s of skin.labels) {
  const c = codeLabels.find(l => !l.used && l.t === s.text);
  if (!c) { warnings.push('label "' + s.text + '" is not drawn by the code (PanelLabels in src/tracker/Tracker.cpp)'); continue; }
  c.used = true;
  const diffs = [];
  if (Math.abs(c.x - s.x) > TOL || Math.abs(c.y - s.y) > TOL) diffs.push('position ' + s.x + ',' + s.y + ' (code: ' + R(c.x) + ',' + R(c.y) + ')');
  if (Math.abs(c.px * model.PX - s.size) > 0.01) diffs.push('size ' + s.size + ' mm (code: ' + R(c.px * model.PX) + ')');
  if ((c.font === 'display' ? 'display' : 'text') !== (s.font || 'text')) diffs.push('font ' + s.font + ' (code: ' + (c.font || 'text') + ')');
  if (hex(s.color) !== c.col.toLowerCase()) diffs.push('colour ' + s.color + ' (code: ' + c.col + ')');
  if (diffs.length) warnings.push('label "' + s.text + '": ' + diffs.join(', ') + ' - change PanelLabels (and panel_model.mjs) by hand');
}
for (const c of codeLabels.filter(l => !l.used))
  warnings.push('the code draws "' + c.t + '", which the skin has no label for');

for (const w of warnings) console.log('WARN: ' + w);
if (errors.length) {
  for (const e of errors) console.log('ERROR: ' + e);
  console.log('layout.json not changed: the skin is not a regular grid (' + errors.length + ' widget(s) out of line).');
  process.exit(1);
}

const changed = Object.keys(L).filter(k => JSON.stringify(L[k]) !== JSON.stringify(old[k]));
if (!changed.length) { console.log('layout.json is up to date with the skin.'); process.exit(0); }
for (const k of changed) console.log((dry ? 'would set ' : 'set ') + k + ': ' + old[k] + ' -> ' + L[k]);
if (check) process.exit(1);
if (dry) process.exit(0);
fs.writeFileSync(layoutPath, JSON.stringify(L, null, 2) + '\n');
execFileSync(process.execPath, [path.join(root, 'tools/tracker/gen_panel.mjs')], { stdio: 'inherit' });
console.log('Rebuild (sh build.sh) to see it in Rack.');
