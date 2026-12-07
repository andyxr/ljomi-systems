#!/usr/bin/env node
// Changes the width (HP) of a module that hasn't been released yet:
//   node tools/set_hp.mjs <Slug | design/<dir>/<Slug>.skin.json> --hp=N [--center] [--template] [--dry-run]
//
// A module's width lives in two files that have to agree: the skin (module.hp) and the panel SVG's root
// width/viewBox, which is what Rack sizes the module from. This updates both, then reruns gen_skin so <Slug>Skin.hpp
// follows, and fixes the "N HP" note in src/<dir>/<Slug>.cpp.
//
// The panel artwork:
//   - still the untouched template for the old width: replaced by tools/templates/<N>hp.svg.
//   - drawn on: the root is resized (the viewBox keeps 1 unit = 1 mm) and the drawing stays where it is, anchored
//     at the left edge. Widen or narrow the background yourself, or pass --template to start over from
//     tools/templates/<N>hp.svg (the old panel is kept as design/<dir>/<Slug>-<old>hp.svg).
//
// Controls, displays and labels keep their positions, except labels centred on the old panel (the title and byline
// new_module adds), which move to the new centre. --center shifts everything by half the change instead, so the
// layout stays centred. Anything that ends up off the panel is listed; the editor's Problems panel shows the rest.
//
// Refuses once any part of the interface is published: a released module changing width breaks users' racks.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const opt = k => { const a = args.find(x => x.startsWith('--' + k + '=')); return a && a.slice(k.length + 3); };
const dry = args.includes('--dry-run'), center = args.includes('--center'), useTemplate = args.includes('--template');
const target = args.find(a => !a.startsWith('--'));
const rel = f => path.relative(root, f).split(path.sep).join('/');
const fail = msg => { console.error('set_hp: ' + msg); process.exit(1); };
const HP_MM = 5.08, H = 128.5;
const mmOf = hp => +(hp * HP_MM).toFixed(2);
const r3 = n => Math.round(n * 1000) / 1000;
const fmt = n => String(+n.toFixed(5));

const known = ['hp', 'center', 'template', 'dry-run'];
for (const a of args) if (a.startsWith('--') && !known.includes(a.slice(2).split('=')[0])) fail('unknown option ' + a);
if (!target || opt('hp') == null) fail('usage: node tools/set_hp.mjs <Slug | path/to/Slug.skin.json> --hp=N [--center] [--template] [--dry-run]');
const hp = +opt('hp');
if (!Number.isInteger(hp) || hp < 3 || hp > 84) fail('--hp must be a whole number of HP (3..84).');

// ---- the skin ----------------------------------------------------------------------------------------------------
const skinPath = target.endsWith('.json')
  ? path.resolve(target)
  : path.join(root, 'design', target.toLowerCase(), target + '.skin.json');
if (!fs.existsSync(skinPath)) fail(rel(skinPath) + ' not found.');
const skin = JSON.parse(fs.readFileSync(skinPath, 'utf8'));
const slug = skin.module.slug, oldHp = skin.module.hp;
const dir = path.basename(path.dirname(skinPath));
if (oldHp === hp) { console.log(slug + ' is already ' + hp + ' HP.'); process.exit(0); }

const pub = skin.interface?.published;
const pubPath = path.join(path.dirname(skinPath), slug + '.published.json');
const record = fs.existsSync(pubPath) ? JSON.parse(fs.readFileSync(pubPath, 'utf8')) : null;
const lists = ['params', 'inputs', 'outputs', 'lights'];
if (pub && lists.some(k => pub[k] > 0) || record && (record.version || lists.some(k => record[k]?.length)))
  fail(slug + ' has a published interface' + (pub?.version || record?.version ? ' (' + (pub?.version || record.version) + ')' : '')
    + ', so it has been released. Changing its width would rearrange users\' racks; this tool is for modules in development.');

const oldW = mmOf(oldHp), W = mmOf(hp);

// ---- the panel SVG -----------------------------------------------------------------------------------------------
if (!skin.artwork?.src) fail('the skin has no artwork.src.');
const svgPath = path.resolve(path.dirname(skinPath), skin.artwork.src);
if (!fs.existsSync(svgPath)) fail(rel(svgPath) + ' (the skin\'s artwork) not found.');
const svg = fs.readFileSync(svgPath, 'utf8');
const templatePath = h => path.join(root, 'tools', 'templates', h + 'hp.svg');
const newTemplate = templatePath(hp), oldTemplate = templatePath(oldHp);
const untouched = fs.existsSync(oldTemplate) && fs.readFileSync(oldTemplate, 'utf8') === svg;
const notes = [];
let newSvg, backup = null;

if (useTemplate || untouched) {
  if (!fs.existsSync(newTemplate)) {
    if (useTemplate) fail('--template: there is no ' + rel(newTemplate) + '.');
  } else {
    newSvg = fs.readFileSync(newTemplate, 'utf8');
    if (!untouched) {
      backup = path.join(path.dirname(skinPath), slug + '-' + oldHp + 'hp.svg');
      if (fs.existsSync(backup)) fail(rel(backup) + ' already exists; move it out of the way to keep the current panel there.');
    }
    notes.push(rel(svgPath) + ': replaced by ' + rel(newTemplate) + (backup ? ' (the old panel is kept as ' + rel(backup) + ')' : ', since it was still the ' + oldHp + ' HP template') + '.');
  }
}
if (!newSvg) {
  const m = /<svg\b[^>]*>/.exec(svg);
  if (!m) fail(rel(svgPath) + ' has no <svg> root.');
  let tag = m[0];
  const attr = k => new RegExp('(\\s' + k + '\\s*=\\s*)(["\'])([^"\']*)\\2').exec(tag);
  const w = attr('width'), h = attr('height'), vb = attr('viewBox');
  const wmm = w && /^\s*([\d.]+)\s*mm\s*$/.exec(w[3]);
  if (!wmm || !h || !/mm\s*$/.test(h[3]))
    fail(rel(svgPath) + ': the root <svg> width/height aren\'t in mm. Run node tools/check_panel.mjs --fix ' + rel(svgPath) + ' first.');
  const curW = parseFloat(wmm[1]);
  if (Math.abs(curW - oldW) > 0.05)
    notes.push('note: the panel was ' + curW + ' mm wide, not ' + oldW + ' mm (' + oldHp + ' HP) as the skin said.');
  tag = tag.replace(w[0], w[1] + w[2] + W + 'mm' + w[2]);
  if (vb) {
    const v = vb[3].trim().split(/[\s,]+/).map(Number);
    if (v.length !== 4 || v.some(n => !Number.isFinite(n))) fail(rel(svgPath) + ': can\'t read the viewBox "' + vb[3] + '".');
    v[2] = v[2] * W / curW; // keeps the drawing's units: 1 unit = 1 mm stays 1 mm
    tag = tag.replace(vb[0], vb[1] + vb[2] + v.map(fmt).join(' ') + vb[2]);
  } else tag = tag.replace(/^<svg\b/, '<svg viewBox="0 0 ' + W + ' ' + parseFloat(h[3]) + '"'); // 1 unit = 1 mm
  newSvg = svg.slice(0, m.index) + tag + svg.slice(m.index + m[0].length);
  notes.push(rel(svgPath) + ': resized to ' + W + ' x ' + H + ' mm. The artwork itself is unchanged (anchored left): '
    + (hp > oldHp ? 'extend the background to the new right edge' : 'pull in whatever now sits past the right edge')
    + (fs.existsSync(newTemplate) ? ', or rerun with --template to start from ' + rel(newTemplate) : '') + '.');
}

// ---- move things -------------------------------------------------------------------------------------------------
const dx = center ? (W - oldW) / 2 : 0;
let moved = 0, recentred = 0;
for (const w of skin.widgets || []) if (dx) { w.x = r3(w.x + dx); moved++; }
for (const l of skin.labels || []) {
  if (dx) { l.x = r3(l.x + dx); moved++; }
  else if ((l.align ?? 'center') === 'center' && Math.abs(l.x - oldW / 2) < 0.01) { l.x = r3(W / 2); recentred++; }
}
if (moved) notes.push('shifted ' + moved + ' item(s) right by ' + r3(dx) + ' mm to keep the layout centred.');
if (recentred) notes.push('moved ' + recentred + ' label(s) centred on the old panel to the new centre (' + r3(W / 2) + ' mm).');
skin.module.hp = hp;

const off = [];
for (const w of skin.widgets || []) {
  const name = w.type === 'display' ? 'display ' + (w.id ?? w.widget) : w.type + ' ' + w.id + (w.index != null ? '[' + w.index + ']' : '');
  const [x0, x1] = w.type === 'display' ? [w.x, w.x + (w.w ?? 0)] : [w.x, w.x];
  if (x0 < 0 || x1 > W) off.push(name + ' at x ' + w.x);
}
for (const l of skin.labels || []) if (l.x < 0 || l.x > W) off.push('label "' + l.text + '" at x ' + l.x);

// ---- the module source's "N HP" note ------------------------------------------------------------------------------
const cppPath = path.join(root, 'src', dir, slug + '.cpp');
let cpp = null;
if (fs.existsSync(cppPath)) {
  const text = fs.readFileSync(cppPath, 'utf8');
  const next = text.replace(/(\(edit it in rack-skin-editor\), )\d+( HP\.)/, (_, a, b) => a + hp + b);
  if (next !== text) cpp = next;
}

// ---- write -------------------------------------------------------------------------------------------------------
console.log(slug + ': ' + oldHp + ' HP (' + oldW + ' mm) -> ' + hp + ' HP (' + W + ' mm)' + (dry ? '  [dry run: nothing written]' : ''));
for (const n of notes) console.log('  ' + n);
const writes = [[skinPath, JSON.stringify(skin, null, 2) + '\n'], [svgPath, newSvg]];
if (backup) writes.unshift([backup, svg]);
if (cpp) writes.push([cppPath, cpp]);
for (const [f, text] of writes) {
  if (!dry) fs.writeFileSync(f, text);
  console.log('  ' + (dry ? 'would write ' : 'wrote ') + rel(f));
}
if (off.length) {
  console.log('\n  Off the ' + W + ' mm panel now (move them in the editor):');
  for (const o of off) console.log('    ' + o);
}
if (dry) {
  console.log('  then: node tools/gen_skin.mjs ' + rel(skinPath));
  process.exit(0);
}
console.log('');
execFileSync(process.execPath, [path.join(root, 'tools/gen_skin.mjs'), skinPath], { cwd: root, stdio: 'inherit' });
try { execFileSync(process.execPath, [path.join(root, 'tools/check_panel.mjs'), svgPath], { cwd: root, stdio: 'inherit' }); }
catch { console.warn('set_hp: the panel has problems (above).'); }
console.log('\nReopen the skin in rack-skin-editor to see the new width, then sh build.sh devinstall.');
