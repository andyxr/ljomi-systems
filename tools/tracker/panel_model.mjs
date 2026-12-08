// Shared panel model: control positions, screens and runtime labels, built from tools/tracker/layout.json.
// Used by gen_panel.mjs (template + Layout.hpp) and preview_panel.mjs (browser preview).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

export const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
export const L = JSON.parse(fs.readFileSync(process.env.TRACKER_LAYOUT || path.join(root, 'tools/tracker/layout.json'), 'utf8'));
export const NUM_LANES = 6;
export const FX = [['ROLL', '#34d2ff'], ['REV', '#ff52d9'], ['STOP', '#ff9a2e'], ['STUT', '#f5e14a']];
// Column-header colours (fxLabelColor): STUT darkened to read on platinum.
export const FX_LABEL = ['#34d2ff', '#ff52d9', '#ff9a2e', '#b7a938'];

// Rack draws at 75 px per inch; NanoVG sizes in src/tracker/Tracker.cpp are in these px.
export const PX = 25.4 / 75;

// Colours of what src/tracker/Tracker.cpp draws in code. Keep in sync with LaneDisplay, TransportDisplay and PanelLabels.
// Fonts the plugin ships (res/fonts), as loaded by displayFont() / textFont() in src/tracker/Tracker.cpp.
export const FONTS = { display: 'res/fonts/Unbounded-Light.ttf', text: 'res/fonts/HankenGrotesk-Medium.ttf' };

export const CODE = {
  screenFill: '#080f1e', screenStroke: '#24445a',
  title: '#9ee4aa', dim: '#8b9db3', brand: '#5f9aa6', inkTitle: '#4b5f63', ink: '#24445a',
  laneName: '#648da6', laneLoaded: '#dceBf2'.toLowerCase(), laneTime: '#648da6', barBg: '#14233a', barFill: '#2a6e82', playhead: '#9ee4aa',
  trTime: '#9ee4aa', trInfo: '#8b9db3', scopeLine: '#49c5a8', linkedShade: 'rgba(221,221,221,0.78)',
};

// Footprints of the components TrackerWidget uses (mm). svg: files the preview draws (bg first); "plugin:" = res/components
// of this plugin, otherwise Rack's ComponentLibrary.
export const FOOT = {
  jack: { d: 8.0, color: '#3d8bff', label: 'jack (McJackIn) 8.0 mm', svg: ['plugin:McJackIn'] },
  jackOut: { d: 8.0, color: '#3d8bff', label: 'jack (McJackIn) 8.0 mm', svg: ['plugin:McJackIn'] },
  knob: { d: 10.0, color: '#3ecf6a', label: 'knob (McMedKnob, ticks included) 10 mm', svg: ['plugin:McMedKnob_bg', 'plugin:McMedKnob'] },
  trim: { d: 6.0, color: '#a6e35b', label: 'trimpot (McTrimpot) 6.0 mm', svg: ['plugin:McTrimpot_bg', 'plugin:McTrimpot'] },
  button: { d: 6.10, color: '#ff8a3d', label: 'light button (McLightBezel) 6.1 mm', svg: ['plugin:McLightBezel'] },
  // svgOn: the frame drawn when the control is shown on (the preview demo is playing, so PLAY).
  macButton: { d: 6.5, color: '#ff5a5a', label: 'button (MacButtonSmall) 6.5 mm', svg: ['plugin:button-small-off'], svgOn: ['plugin:button-small-on'] },
};

export const laneY = i => L.LANE_Y0 + i * L.LANE_DY;
export const fxJackX = f => L.FX_JACK_X0 + f * L.FX_DX;
export const fxBtnX = f => fxJackX(f) + L.FX_BTN_DX;

// ---- controls (mirrors TrackerWidget) -------------------------------------
export const controls = [];
// light: the button's light colour (TrackerComponents SquareLight base colour); none = unlit grey window.
const c = (type, x, y, name, light) => controls.push({ type, x, y, name, light });
// Rack's SCHEME colours used by RedLight / YellowLight / GreenLight.
export const LIGHT = { red: '#ed2c24', yellow: '#f9df1c', green: '#90c73e' };
for (let i = 0; i < NUM_LANES; i++) {
  const y = laneY(i), n = i + 1;
  FX.forEach(([fx], f) => {
    c('jack', fxJackX(f), y, n + ' ' + fx + ' in');
    c('button', fxBtnX(f), y, n + ' ' + fx, FX[f][1]);
  });
  c('knob', L.LEN_X, y, n + ' LEN');
  c('jack', L.LEN_CV_X, y, n + ' LEN cv');
  c('knob', L.LVL_X, y, n + ' LVL');
  c('jack', L.LVL_CV_X, y, n + ' LVL cv');
  c('knob', L.MIX_X, y, n + ' MIX');
  c('jack', L.MIX_CV_X, y, n + ' MIX cv');
  c('button', L.MUTE_X, y, n + ' MUTE', LIGHT.red);
  c('jack', L.MUTE_CV_X, y, n + ' MUTE cv');
  c('jackOut', L.OUTL_X, y, n + ' L out');
  c('jackOut', L.OUTR_X, y, n + ' R out');
}
const ty = L.TR_Y;
c('jack', L.CLOCK_X, ty, 'CLOCK in');
c('knob', L.BPM_X, ty, 'BPM');
c('trim', L.OFFSET_X, ty, 'OFFSET');
c('macButton', L.SYNC_X, ty, 'SYNC');
c('macButton', L.PLAY_BTN_X, ty, 'PLAY');
c('jack', L.PLAY_IN_X, ty, 'PLAY in');
c('macButton', L.RESET_BTN_X, ty, 'RESET');
c('jack', L.RESET_IN_X, ty, 'RESET in');
c('jack', L.SEEK_CV_X, ty, 'SEEK cv');
c('jack', L.SEEK_TRIG_X, ty, 'SEEK trig');
c('jackOut', L.POS_X, ty, 'POS out');

// Opaque screens drawn by code on top of the panel.
export const displays = [];
for (let i = 0; i < NUM_LANES; i++)
  displays.push({ kind: 'lane', lane: i, x: L.DISP_X0, y: laneY(i) - L.DISP_H / 2, w: L.DISP_W, h: L.DISP_H, name: 'lane ' + (i + 1) + ' display' });
displays.push({ kind: 'transport', x: L.TRD_X0, y: L.TRD_Y0, w: L.TRD_X1 - L.TRD_X0, h: L.TRD_H, name: 'transport display' });

// Text drawn at runtime by PanelLabels when runtimeLabels is true. px = NanoVG font size; y is the text middle;
// ls = letter spacing in px (nvgTextLetterSpacing).
export const labels = [
  { x: L.W / 2, y: L.TITLE_Y, t: 'T R A C K E R', px: 17.7, col: CODE.inkTitle, font: 'display' },
  { x: L.W / 2 - 10.5, y: L.FOOT_Y, t: 'LJOMI', px: 7.1, col: CODE.ink, font: 'display' },
  { x: L.W / 2 + 12.5, y: L.FOOT_Y, t: 'SYSTEMS', px: 7.1, col: CODE.ink, font: 'display' },
  ...FX.map(([t], f) => ({ x: fxJackX(f) + L.FX_BTN_DX / 2, y: L.HDR_Y, t, px: 9, col: FX_LABEL[f], font: 'display' })),
  ...[['LEN', L.LEN_X], ['CV', L.LEN_CV_X], ['LVL', L.LVL_X], ['CV', L.LVL_CV_X], ['MIX', L.MIX_X], ['CV', L.MIX_CV_X], ['MUTE', L.MUTE_X], ['CV', L.MUTE_CV_X], ['L', L.OUTL_X], ['R', L.OUTR_X]]
    .map(([t, x]) => ({ x, y: L.HDR_Y, t, px: 9, col: CODE.ink, font: 'display' })),
  ...Array.from({ length: NUM_LANES }, (_, i) => ({ x: L.LANE_NUM_X, y: laneY(i), t: String(i + 1), px: 10, col: CODE.ink, lane: i })),
  ...[['CLOCK', L.CLOCK_X], ['BPM', L.BPM_X], ['OFFS', L.OFFSET_X], ['SYNC', L.SYNC_X],
      ['PLAY', (L.PLAY_BTN_X + L.PLAY_IN_X) / 2], ['RESET', (L.RESET_BTN_X + L.RESET_IN_X) / 2],
      ['SEEK', L.SEEK_CV_X], ['TRIG', L.SEEK_TRIG_X], ['POS', L.POS_X]].map(([t, x]) => ({ x, y: L.TR_LABEL_Y, t, px: 8, col: CODE.ink, font: 'display' })),
];

export const r = v => Math.round(v * 1000) / 1000;
export const esc = s => s.replace(/&/g, '&amp;').replace(/</g, '&lt;');
