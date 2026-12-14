#!/usr/bin/env node
// Browser preview of the panel as Rack will show it: artwork + real Rack components + code-drawn
// screens and labels. No build, no Rack restart.
//   node tools/tracker/preview_panel.mjs [panel.svg] [--guides] [--empty] [--no-png]
// Writes build/preview/panel.html and (via headless Edge/Chrome) build/preview/panel.png.
//   --guides  overlay control footprints and screen outlines
//   --empty   screens show the empty state instead of two demo stems
//   --unit=N  draw unit N of a chain (1 = lanes 7-12, 2 = lanes 13-18): renumbered lanes, "+" title, shaded tempo
//   --out=F   PNG path (default build/preview/panel.png)
// Set RACK_DIR if Rack is not in its default install folder (used for the component SVGs): on macOS that is the
// app's Contents/Resources.
import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { pathToFileURL } from 'node:url';
import { root, L, FOOT, PX, CODE, FONTS, controls, displays, labels, r, esc } from './panel_model.mjs';

const args = process.argv.slice(2);
const flag = f => args.includes(f);
const opt = k => { const a = args.find(a => a.startsWith('--' + k + '=')); return a && a.slice(k.length + 3); };
const svgPath = path.resolve(root, args.find(a => !a.startsWith('--')) || 'res/Tracker.svg');
const UNIT = +(opt('unit') || 0); // mirrors Tracker::dispUnit
const outDir = path.join(root, 'build/preview');
const SCALE = 10; // screen px per mm

const rackDir = [process.env.RACK_DIR, 'C:/Program Files/VCV/Rack2Free', 'C:/Program Files/VCV/Rack2Pro',
  '/Applications/VCV Rack 2 Free.app/Contents/Resources', '/Applications/VCV Rack 2 Pro.app/Contents/Resources']
  .find(d => d && fs.existsSync(path.join(d, 'res/ComponentLibrary')));
if (!rackDir) console.warn('Rack install not found (set RACK_DIR): drawing plain circles and a fallback font.');

// ---- panel artwork ---------------------------------------------------------
const art = fs.readFileSync(svgPath, 'utf8').replace(/^\s*<\?xml[^>]*>\s*/, '');
const artInner = art.replace(/^[\s\S]*?<svg[^>]*>/, '').replace(/<\/svg>\s*$/, '');

// ---- components ------------------------------------------------------------
const compCache = {};
function component(name) {
  if (compCache[name] !== undefined) return compCache[name];
  const f = name.startsWith('plugin:') ? path.join(root, 'res/components', name.slice(7) + '.svg')
    : rackDir && path.join(rackDir, 'res/ComponentLibrary', name + '.svg');
  if (!f || !fs.existsSync(f)) return (compCache[name] = null);
  const s = fs.readFileSync(f, 'utf8');
  const tag = s.match(/<svg[\s\S]*?>/)[0];
  const dim = a => { const m = tag.match(new RegExp('\\s' + a + '="([\\d.]+)(mm|px)?"')); return m[2] === 'mm' ? +m[1] : +m[1] * PX; };
  return (compCache[name] = { href: 'data:image/svg+xml;base64,' + Buffer.from(s).toString('base64'), w: dim('width'), h: dim('height') });
}

let comps = '';
// Screws at Rack's standard positions (brand::addScrews in src/common/Brand.hpp).
{
  const scr = component('ScrewSilver'), g = 5.08;
  if (scr)
    for (const [x, y] of [[g, 0], [L.W - 2 * g, 0], [g, L.H - g], [L.W - 2 * g, L.H - g]])
      comps += '<image href="' + scr.href + '" x="' + r(x) + '" y="' + r(y) + '" width="' + r(scr.w) + '" height="' + r(scr.h) + '"/>\n';
}
for (const k of controls) {
  const f = FOOT[k.type];
  const imgs = (k.name === 'PLAY' && f.svgOn ? f.svgOn : f.svg).map(component);
  if (imgs.every(Boolean)) {
    for (const im of imgs)
      comps += '<image href="' + im.href + '" x="' + r(k.x - im.w / 2) + '" y="' + r(k.y - im.h / 2) + '" width="' + r(im.w) + '" height="' + r(im.h) + '"/>\n';
  }
  else {
    comps += '<circle cx="' + k.x + '" cy="' + k.y + '" r="' + f.d / 2 + '" fill="#2a2a2a" stroke="#888" stroke-width="0.3"/>\n';
  }
}

// Light windows (trackercomponents::SquareLight): 4 mm rounded square, unlit = dark grey tinted 22% toward the
// light colour. None is lit in the demo.
{
  const mix = (a, b, t) => '#' + [1, 3, 5].map(i => Math.round(parseInt(a.substr(i, 2), 16) * (1 - t) + parseInt(b.substr(i, 2), 16) * t).toString(16).padStart(2, '0')).join('');
  for (const k of controls) {
    if (k.type !== 'button') continue;
    const fill = k.light ? mix('#2b2e33', k.light, 0.22) : '#2b2e33';
    comps += '<rect x="' + r(k.x - 2) + '" y="' + r(k.y - 2) + '" width="4" height="4" rx="0.8" fill="' + fill + '" stroke="rgba(0,0,0,0.31)" stroke-width="' + r(0.5 * PX) + '"/>\n';
  }
}

// ---- code-drawn screens (mirror LaneDisplay / TransportDisplay, in Rack px) --
const fmtTime = s => { const m = Math.floor(s / 60); return m + ':' + (s - m * 60).toFixed(1).padStart(4, '0'); };
const DEMO_NAMES = [['drums.wav', 'bass and synth stem.wav'], ['vocals.wav', 'pads.wav'], ['percussion.wav', 'fx and risers.wav']];
const DEMO = flag('--empty') ? [] : DEMO_NAMES[UNIT % 3].map(name => ({ name, dur: 192.4, pos: 0.35 }));
const text = (x, y, s, px, col, anchor = 'start', base = 'text-before-edge', extra = '') =>
  '<text x="' + r(x) + '" y="' + r(y) + '" font-size="' + px + '" fill="' + col + '" text-anchor="' + anchor + '" dominant-baseline="' + base + '"' + extra + '>' + esc(s) + '</text>\n';

let screens = '';
for (const d of displays) {
  const w = d.w / PX, h = d.h / PX;
  let s = '<rect x="0" y="0" width="' + r(w) + '" height="' + r(h) + '" rx="2" fill="' + CODE.screenFill + '" stroke="' + CODE.screenStroke + '" stroke-width="0.7"/>\n';
  if (d.kind === 'lane') {
    const pad = 4, barY = h - 9, barH = 5, barW = w - 2 * pad;
    const demo = DEMO[d.lane];
    // Name and duration are fitted in the page script below, mirroring fitText() in src/tracker/Tracker.cpp.
    s += text(pad, 3, demo ? demo.name : 'click to load', 10.5, demo ? CODE.laneLoaded : CODE.laneName, 'start', 'text-before-edge', ' class="fit-name" data-avail="' + r(w - 2 * pad) + '"');
    if (demo) s += text(w - pad, 3, fmtTime(demo.dur), 10.5, CODE.laneTime, 'end', 'text-before-edge', ' class="fit-right"');
    s += '<rect x="' + pad + '" y="' + r(barY) + '" width="' + r(barW) + '" height="' + barH + '" fill="' + CODE.barBg + '"/>\n';
    if (demo) {
      const mx = pad + barW * demo.pos;
      s += '<rect x="' + pad + '" y="' + r(barY) + '" width="' + r(mx - pad) + '" height="' + barH + '" fill="' + CODE.barFill + '"/>\n';
      s += '<rect x="' + r(mx - 0.75) + '" y="' + r(barY - 1.5) + '" width="1.5" height="' + (barH + 3) + '" fill="' + CODE.playhead + '"/>\n';
    }
  }
  else {
    const t = DEMO.length ? DEMO[0].dur * DEMO[0].pos : 0, mx = DEMO.length ? DEMO[0].dur : 0;
    s += text(5, 4, fmtTime(t) + ' / ' + fmtTime(mx), 15, CODE.trTime);
    const first = UNIT * 6 + 1;
    s += text(5, 21, UNIT > 0 ? 'LINKED: LANES ' + first + '-' + (first + 5) : '120.0 BPM INT', 10.5, CODE.trInfo);
    // Scope (TransportDisplay::drawScope): demo trace in a unit-wide box, placed after the text by the page script.
    if (DEMO.length) {
      const y0 = 4, y1 = h - 4, mid = (y0 + y1) / 2, half = (y1 - y0) / 2, N = 200;
      const v = k => half * (0.45 * Math.sin(k * 0.094) + 0.2 * Math.sin(k * 0.31 + 1) + 0.08 * Math.sin(k * 1.3));
      let d = '';
      for (let k = 0; k < N; k++) d += (k ? 'L' : 'M') + r(k / (N - 1)) + ',' + r(mid - v(k));
      s += '<path class="scope" data-right="' + r(w - 5) + '" d="' + d + '" fill="none" stroke="' + CODE.scopeLine + '" stroke-width="1" vector-effect="non-scaling-stroke"/>\n';
    }
  }
  screens += '<g transform="translate(' + r(d.x) + ',' + r(d.y) + ') scale(' + PX + ')">\n' + s + '</g>\n';
}

// ---- runtime labels ------------------------------------------------------
let lbls = '';
// A linked unit (PanelLabels): "+" on the title, lanes numbered from 7 or 13.
const unitLabel = lb => UNIT > 0 && lb.t === 'T R A C K E R' ? { ...lb, t: lb.t + ' +' }
  : lb.lane !== undefined ? { ...lb, t: String(UNIT * 6 + lb.lane + 1) } : lb;
if (L.runtimeLabels)
  for (const lb of labels.map(unitLabel))
    lbls += '<g transform="translate(' + r(lb.x) + ',' + r(lb.y) + ') scale(' + PX + ')">' + text(0, 0, lb.t, lb.px, lb.col, lb.a || 'middle', 'middle', (lb.font === 'display' ? ' class="display"' : '') + (lb.ls ? ' letter-spacing="' + lb.ls + '"' : '')) + '</g>\n';

// LinkedShade: over CLOCK/BPM/OFFS/SYNC while linked.
if (UNIT > 0) {
  const x0 = L.CLOCK_X - 5, y0 = L.TR_LABEL_Y - 3;
  lbls += '<rect x="' + r(x0) + '" y="' + r(y0) + '" width="' + r(L.SYNC_X + 5 - x0) + '" height="' + r(L.TR_Y + 5 - y0) + '" rx="' + r(2 * PX) + '" fill="' + CODE.linkedShade + '"/>\n';
}

// ---- optional guides -----------------------------------------------------
let guides = '';
if (flag('--guides')) {
  for (const k of controls) {
    const f = FOOT[k.type];
    guides += '<circle cx="' + k.x + '" cy="' + k.y + '" r="' + r(f.d / 2 + 1) + '" fill="none" stroke="' + f.color + '" stroke-width="0.15" stroke-dasharray="0.6,0.6"/>\n';
    guides += '<circle cx="' + k.x + '" cy="' + k.y + '" r="' + r(f.d / 2) + '" fill="none" stroke="' + f.color + '" stroke-width="0.2"/>\n';
  }
  for (const d of displays)
    guides += '<rect x="' + d.x + '" y="' + d.y + '" width="' + d.w + '" height="' + d.h + '" fill="none" stroke="#ff3030" stroke-width="0.25"/>\n';
}

// ---- page ----------------------------------------------------------------
const face = (name, rel) => '@font-face{font-family:' + name + ';src:url(data:font/ttf;base64,' + fs.readFileSync(path.join(root, rel)).toString('base64') + ');}';
const fontFace = face('TJDisplay', FONTS.display) + face('TJText', FONTS.text);
// Trim lane names like fitText(): name first, duration only if both fit.
const fitScript = '<script>document.fonts.ready.then(() => { for (const p of document.querySelectorAll(".scope")) {' +
  'const ts = [...p.parentNode.querySelectorAll("text")], x0 = Math.max(...ts.map(t => 5 + t.getComputedTextLength())) + 8, x1 = +p.dataset.right;' +
  'p.setAttribute("transform", "translate(" + x0 + ",0) scale(" + (x1 - x0) + ",1)"); } for (const n of document.querySelectorAll(".fit-name")) {' +
  'const avail = +n.dataset.avail, rt = n.parentNode.querySelector(".fit-right"), w = e => e.getComputedTextLength();' +
  'if (rt && w(n) + 4 + w(rt) > avail) rt.remove();' +
  'if (w(n) > avail) { let s = n.textContent; do { s = s.slice(0, -1); n.textContent = s + "~"; } while (s && w(n) > avail); } } });</script>';
const W = Math.round(L.W * SCALE), H = Math.round(L.H * SCALE);
const html = '<!doctype html><html><head><meta charset="utf-8"><title>Ljomi Tracker panel preview</title><style>' + fontFace +
  'html,body{margin:0;background:#202020}svg{display:block}text{font-family:TJText,sans-serif}text.display{font-family:TJDisplay,sans-serif}</style></head><body>\n' +
  '<svg xmlns="http://www.w3.org/2000/svg" width="' + W + '" height="' + H + '" viewBox="0 0 ' + L.W + ' ' + L.H + '">\n' +
  '<g id="art">' + artInner + '</g>\n<g id="components">\n' + comps + '</g>\n<g id="screens">\n' + screens +
  '</g>\n<g id="labels">\n' + lbls + '</g>\n<g id="guides">\n' + guides + '</g>\n</svg>\n' + fitScript + '\n</body></html>\n';

fs.mkdirSync(outDir, { recursive: true });
const htmlPath = path.join(outDir, UNIT > 0 ? 'panel-unit' + UNIT + '.html' : 'panel.html');
fs.writeFileSync(htmlPath, html);
console.log('wrote ' + path.relative(root, htmlPath) + ' (' + path.relative(root, svgPath) + ')');

if (!flag('--no-png')) {
  const browser = [process.env.BROWSER,
    'C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe', 'C:/Program Files/Microsoft/Edge/Application/msedge.exe',
    'C:/Program Files/Google/Chrome/Application/chrome.exe',
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome', '/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge'].find(b => b && fs.existsSync(b));
  if (!browser) {
    console.warn('No Edge/Chrome found (set BROWSER): open the HTML instead.');
  }
  else {
    const png = opt('out') ? path.resolve(root, opt('out')) : path.join(outDir, 'panel.png');
    fs.mkdirSync(path.dirname(png), { recursive: true });
    const res = spawnSync(browser, ['--headless=new', '--disable-gpu', '--hide-scrollbars', '--virtual-time-budget=3000', '--window-size=' + W + ',' + H,
      '--screenshot=' + png, pathToFileURL(htmlPath).href], { stdio: 'ignore', timeout: 60000 });
    if (res.status === 0 && fs.existsSync(png)) console.log('wrote ' + path.relative(root, png));
    else console.warn('screenshot failed: open the HTML instead.');
  }
}
