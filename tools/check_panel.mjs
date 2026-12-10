#!/usr/bin/env node
// Checks panel SVGs for things Rack's renderer (nanosvg) can't draw.
//   node tools/check_panel.mjs [--fix] [file.svg ...]   (default: res/*.svg)
// --fix rewrites the root <svg> to width="<W>mm" height="128.5mm" viewBox="0 0 <W> 128.5" when an editor saved it
// without units (SVG-Edit writes width="50.8" height="128.5" and drops the viewBox, which Rack reads as pixels).
// The checks live in tools/core/check_panel.mjs, which rack-skin-editor also runs on the artwork it shows.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { fixRoot, lintPanel } from './core/check_panel.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const fix = process.argv.includes('--fix');
let files = process.argv.slice(2).filter(a => a !== '--fix');
if (!files.length)
  files = fs.readdirSync(path.join(root, 'res')).filter(f => f.endsWith('.svg')).map(f => path.join(root, 'res', f));

let bad = 0;
for (const f of files) {
  let raw = fs.readFileSync(f, 'utf8');
  if (fix) {
    const fixed = fixRoot(raw);
    if (fixed) { fs.writeFileSync(f, fixed); raw = fixed; console.log(path.relative(root, f) + ': fixed the root <svg> size'); }
  }
  const issues = lintPanel(raw);
  console.log(path.relative(root, f) + ': ' + (issues.length ? '' : 'OK'));
  for (const [level, msg] of issues) {
    console.log('  ' + level.toUpperCase() + ': ' + msg);
    if (level === 'error') bad++;
  }
}
process.exit(bad ? 1 : 0);
