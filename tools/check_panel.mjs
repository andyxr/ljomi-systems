#!/usr/bin/env node
// Checks panel SVGs for things Rack's renderer (nanosvg) can't draw.
//   node tools/check_panel.mjs [--fix] [file.svg ...]   (default: res/*.svg)
// --fix rewrites the root <svg> to width="<W>mm" height="128.5mm" viewBox="0 0 <W> 128.5" when an editor saved it
// without units (SVG-Edit writes width="50.8" height="128.5" and drops the viewBox, which Rack reads as pixels).
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const HP = 5.08, H = 128.5; // Eurorack: panels are whole HP wide and 128.5 mm tall
const fix = process.argv.includes('--fix');
let files = process.argv.slice(2).filter(a => a !== '--fix');
if (!files.length)
  files = fs.readdirSync(path.join(root, 'res')).filter(f => f.endsWith('.svg')).map(f => path.join(root, 'res', f));

// Remove hidden groups (display:none), which Rack skips, so their content isn't flagged.
function stripHidden(svg) {
  let out = svg, changed = true;
  while (changed) {
    changed = false;
    out = out.replace(/<g\b[^>]*(?:display\s*:\s*none|display="none")[^>]*>(?:(?!<g\b)[\s\S])*?<\/g>/, () => { changed = true; return ''; });
  }
  return out;
}

const RULES = [
  [/<text\b/, 'error', 'contains <text>: Rack ignores it. Convert text to paths (Inkscape: Path > Object to Path).'],
  [/<image\b/, 'error', 'contains an embedded image: Rack cannot draw bitmaps in panels.'],
  [/<style\b/, 'error', 'contains a CSS <style> block: Rack ignores classes. Use inline attributes (Illustrator: Styling = Presentation Attributes).'],
  [/\bfilter\s*[=:]/, 'warn', 'uses filters (blur/shadow): they will not render.'],
  [/\bmask\s*[=:]/, 'warn', 'uses masks: they will not render.'],
  [/clip-path\s*[=:]/, 'warn', 'uses clip paths: they are ignored, so clipped content shows in full.'],
  [/<use\b/, 'warn', 'uses <use>/clones: they will not render. Unlink clones first.'],
  [/<pattern\b/, 'warn', 'uses pattern fills: they will not render.'],
];

function attr(tag, k) { return (tag.match(new RegExp('\\s' + k + '\\s*=\\s*["\']([^"\']*)["\']')) || [])[1]; }
function unitless(v) { const m = v && /^\s*([\d.]+)\s*(px)?\s*$/.exec(v); return m ? parseFloat(m[1]) : null; }

// A root saved without units but drawn in mm (height 128.5): restore the mm size and a matching viewBox.
// Returns the fixed text, or null when there's nothing this can safely fix.
function fixRoot(text) {
  const tag = (text.match(/<svg\b[^>]*>/) || [''])[0];
  if (!tag || /\swidth="[\d.]+mm"/.test(tag)) return null;
  const vb = (attr(tag, 'viewBox') || '').trim().split(/[\s,]+/).map(Number);
  const w = unitless(attr(tag, 'width')) ?? (vb.length === 4 ? vb[2] : null);
  const h = unitless(attr(tag, 'height')) ?? (vb.length === 4 ? vb[3] : null);
  if (w == null || h == null || Math.abs(h - H) > 0.05) return null;
  const hp = Math.round(w / HP);
  if (!hp || Math.abs(w - hp * HP) > 0.05) return null;
  const W = +(hp * HP).toFixed(2);
  let t = tag.replace(/\s(width|height|viewBox)\s*=\s*("[^"]*"|'[^']*')/g, '');
  t = t.replace(/^<svg\b/, '<svg width="' + W + 'mm" height="' + H + 'mm" viewBox="0 0 ' + W + ' ' + H + '"');
  return text.replace(tag, () => t);
}

let bad = 0;
for (const f of files) {
  let raw = fs.readFileSync(f, 'utf8');
  const issues = [];
  if (fix) {
    const fixed = fixRoot(raw);
    if (fixed) { fs.writeFileSync(f, fixed); raw = fixed; console.log(path.relative(root, f) + ': fixed the root <svg> size'); }
  }
  const svg = stripHidden(raw);
  const tag = (raw.match(/<svg\b[^>]*>/) || [''])[0];
  const w = (tag.match(/\swidth="([\d.]+)mm"/) || [])[1], h = (tag.match(/\sheight="([\d.]+)mm"/) || [])[1];
  const vb = (attr(tag, 'viewBox') || '').trim().split(/[\s,]+/).map(Number);
  if (!w || !h) {
    const uw = unitless(attr(tag, 'width')), uh = unitless(attr(tag, 'height'));
    if (uw != null && uh != null && Math.abs(uh - H) < 0.05)
      issues.push(['error', 'width/height have no units (' + uw + ' x ' + uh + '), so Rack reads them as pixels and draws the panel '
        + +(uw * 25.4 / 75).toFixed(1) + ' mm wide. SVG-Edit saves panels this way: run with --fix after saving.']);
    else issues.push(['warn', 'width/height are not in mm; expected N x ' + HP + 'mm by ' + H + 'mm.']);
  } else {
    const hp = Math.round(w / HP);
    if (Math.abs(w - hp * HP) > 0.05) issues.push(['error', 'width ' + w + ' mm is not a whole number of HP (' + HP + ' mm each).']);
    if (Math.abs(h - H) > 0.05) issues.push(['error', 'height is ' + h + ' mm; expected ' + H + ' mm.']);
    if (vb.length !== 4 || Math.abs(vb[2] - w) > 0.01 || Math.abs(vb[3] - h) > 0.01)
      issues.push(['warn', 'the viewBox is not in mm (' + (vb.length === 4 ? vb[2] + ' x ' + vb[3] : 'none') + '), so the coordinates an SVG editor shows '
        + 'won\'t match rack-skin-editor\'s. Expected viewBox="0 0 ' + +w + ' ' + +h + '" (1 unit = 1 mm).']);
  }
  if (/id="guides"/.test(svg)) issues.push(['warn', 'the GUIDES layer is still visible; hide or delete it.']);
  for (const [re, level, msg] of RULES) if (re.test(svg)) issues.push([level, msg]);
  console.log(path.relative(root, f) + ': ' + (issues.length ? '' : 'OK'));
  for (const [level, msg] of issues) {
    console.log('  ' + level.toUpperCase() + ': ' + msg);
    if (level === 'error') bad++;
  }
}
process.exit(bad ? 1 : 0);
