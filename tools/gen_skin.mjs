#!/usr/bin/env node
// Generates a module's C++ scaffolding from its skin file (the rack-skin-editor format, spec v1):
//   node tools/gen_skin.mjs design/<module>/<Slug>.skin.json [--out=src/<module>/<Slug>Skin.hpp] [--check]
//   node tools/gen_skin.mjs --components=design/components.json [--out=src/common/CustomComponents.hpp] [--check]
//
// Writes one header, src/<module>/<Slug>Skin.hpp (never edit it by hand), with:
//   struct <Slug>Skin     the enums (in the skin's interface order), configure(Module*) with every config* call and
//                         name, addWidgets(widget, module) placing every control, and SameInterface<M>, a compile-time
//                         check that a hand-written module's enums match the skin.
//   <Slug>Light_<colour>  light classes for theme / hex light colours.
//   namespace <Slug>Theme the theme colours and fonts.
//   struct <Slug>SkinLabels  the panel text, while artwork.runtimeLabels is true.
// The plugin's own controls live in one component library, design/components.json (the skin's componentLibrary
// points at it; rack-skin-editor's component builder writes it). Every class in it that isn't marked external is
// written to src/common/CustomComponents.hpp (also never edited by hand), which the skin header includes. The second
// form above writes only that header, e.g. before any skin uses the library.
// Displays (code-drawn screens) are placed through a method the module widget defines, one per display class:
//   void add<Class>(int index, math::Rect box)      e.g. void addLaneDisplay(int index, math::Rect box)
//
// The append-only rule: entries the skin marks as published are recorded in <Slug>.published.json next to the skin.
// Patches save controls by enum index, so the generator refuses to write if any of them was renamed, resized,
// removed or reordered. Publishing more entries (the editor's "Mark interface as published") extends the record.
//
// The logic lives in tools/core/gen_skin.mjs, which rack-skin-editor also runs each time it saves a skin.
// --check: write nothing; exit 1 if the header (or the published record) is out of date. For tests/CI.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { genSkin, genComponents } from './core/gen_skin.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const opt = k => { const a = args.find(x => x.startsWith('--' + k + '=')); return a && a.slice(k.length + 3); };
const checkOnly = args.includes('--check');
const skinArg = args.find(a => !a.startsWith('--'));
const fail = msg => { console.error('gen_skin: ' + msg); process.exit(1); };
// Paths given on the command line, as the core wants them: relative to the plugin root, '/'-separated.
const rel = f => path.relative(root, path.resolve(f)).split(path.sep).join('/');
const io = {
  read: async p => { const f = path.resolve(root, p); return fs.existsSync(f) ? fs.readFileSync(f, 'utf8') : null; },
  exists: async p => fs.existsSync(path.resolve(root, p)),
};

const componentsArg = opt('components');
if (!componentsArg && !skinArg) fail('usage: node tools/gen_skin.mjs design/<module>/<Slug>.skin.json [--out=..] [--check]\n       node tools/gen_skin.mjs --components=design/components.json [--out=..] [--check]');
const out = opt('out') && rel(opt('out'));
const r = componentsArg ? await genComponents(rel(componentsArg), io, { out }) : await genSkin(rel(skinArg), io, { out });
if (r.errors.length) fail(r.errors.length === 1 ? r.errors[0] : r.errors.length + ' error(s) in ' + (componentsArg || skinArg) + ':\n  ' + r.errors.join('\n  '));
for (const w of r.warnings) console.warn('warning: ' + w);

const isLock = o => o.path.endsWith('.published.json');
if (checkOnly) {
  const stale = r.outputs.filter(o => o.text !== o.current).map(o => o.path);
  for (const o of r.outputs) if (o.text === o.current && !isLock(o)) console.log(o.path + ': up to date');
  if (stale.length) fail('out of date: ' + stale.join(', ') + ' (run node tools/gen_skin.mjs ' + (componentsArg ? '--components=' + componentsArg : skinArg) + ')');
  process.exit(0);
}
for (const o of r.outputs) {
  const changed = o.text !== o.current, always = !componentsArg && o === r.outputs[0];
  // The skin header is always rewritten (touching it is how a build notices); the others only when they change.
  if (changed || always) {
    const f = path.resolve(root, o.path);
    fs.mkdirSync(path.dirname(f), { recursive: true });
    fs.writeFileSync(f, o.text);
  }
  if (isLock(o)) { if (changed) console.log((o.current == null ? 'wrote ' : 'updated ') + o.path + ' (published ' + (JSON.parse(o.text).version ?? 'nothing yet') + ')'); }
  else console.log(changed || always ? 'wrote ' + o.path : o.path + ': unchanged');
}
