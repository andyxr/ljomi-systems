#!/usr/bin/env node
// Removes embedded <image> elements from panel SVGs. Rack (nanosvg) can't draw bitmaps, and SVG-Edit leaves its
// component placement pictures (id="pic-...", base64 data) in <defs> when you save, so check_panel.mjs fails on them.
// A <defs> block left empty is removed too. Everything else in the file is kept byte for byte.
//   node tools/strip_svg_images.mjs [--dry-run] [file.svg ...]   (default: res/*.svg)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const dry = process.argv.includes('--dry-run');
let files = process.argv.slice(2).filter(a => a !== '--dry-run');
if (!files.length)
  files = fs.readdirSync(path.join(root, 'res')).filter(f => f.endsWith('.svg')).map(f => path.join(root, 'res', f));

const IMAGE = /[ \t]*<image\b(?:[^>"']|"[^"]*"|'[^']*')*?(?:\/>|>[\s\S]*?<\/image>)[ \t]*\r?\n?/g;
const EMPTY_DEFS = /[ \t]*<defs\b[^>]*>\s*<\/defs>[ \t]*\r?\n?|[ \t]*<defs\b[^>]*\/>[ \t]*\r?\n?/g;

let total = 0;
for (const f of files) {
  const before = fs.readFileSync(f, 'utf8');
  const ids = [];
  let after = before.replace(IMAGE, m => { ids.push((m.match(/\sid\s*=\s*["']([^"']*)["']/) || [])[1] || '(no id)'); return ''; });
  if (!ids.length) { console.log(path.relative(root, f) + ': no images'); continue; }
  after = after.replace(EMPTY_DEFS, '');
  for (const id of ids) {
    const ref = new RegExp('href\\s*=\\s*["\']#' + id.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '["\']');
    if (ref.test(after)) console.log('  WARN: ' + id + ' is still referenced (<use>); that reference now points nowhere');
  }
  total += ids.length;
  console.log(path.relative(root, f) + ': ' + (dry ? 'would remove ' : 'removed ') + ids.length + ' image(s), ' +
    (before.length - after.length) + ' bytes: ' + ids.join(', '));
  if (!dry) fs.writeFileSync(f, after);
}
if (dry && total) console.log('(dry run: nothing written)');
