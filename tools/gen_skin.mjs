#!/usr/bin/env node
// Generates a module's C++ scaffolding from its skin file (the rack-skin-editor format, spec v1):
//   node tools/gen_skin.mjs design/<module>/<Slug>.skin.json [--out=src/<module>/<Slug>Skin.hpp] [--check]
//
// Writes one header, src/<module>/<Slug>Skin.hpp (never edit it by hand), with:
//   struct <Slug>Skin     the enums (in the skin's interface order), configure(Module*) with every config* call and
//                         name, addWidgets(widget, module) placing every control, and SameInterface<M>, a compile-time
//                         check that a hand-written module's enums match the skin.
//   <Slug>Light_<colour>  light classes for theme / hex light colours.
//   namespace <Slug>Theme the theme colours and fonts.
//   struct <Slug>SkinLabels  the panel text, while artwork.runtimeLabels is true.
// Displays (code-drawn screens) are placed through a method the module widget defines, one per display class:
//   void add<Class>(int index, math::Rect box)      e.g. void addLaneDisplay(int index, math::Rect box)
//
// The append-only rule: entries the skin marks as published are recorded in <Slug>.published.json next to the skin.
// Patches save controls by enum index, so the generator refuses to write if any of them was renamed, resized,
// removed or reordered. Publishing more entries (the editor's "Mark interface as published") extends the record.
//
// --check: write nothing; exit 1 if the header (or the published record) is out of date. For tests/CI.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const opt = k => { const a = args.find(x => x.startsWith('--' + k + '=')); return a && a.slice(k.length + 3); };
const checkOnly = args.includes('--check');
const skinArg = args.find(a => !a.startsWith('--'));
const fail = msg => { console.error('gen_skin: ' + msg); process.exit(1); };
if (!skinArg) fail('usage: node tools/gen_skin.mjs design/<module>/<Slug>.skin.json [--out=..] [--check]');

const skinPath = path.resolve(skinArg);
const skin = JSON.parse(fs.readFileSync(skinPath, 'utf8'));
if (skin.specVersion !== 1) fail('specVersion ' + skin.specVersion + ' is not supported (expected 1).');
const slug = skin.module.slug;
if (!/^[A-Za-z][A-Za-z0-9_]*$/.test(slug)) fail('module slug "' + slug + '" must be a C++ identifier.');
const moduleDir = path.basename(path.dirname(skinPath));
const outPath = path.resolve(opt('out') || path.join(root, 'src', moduleDir, slug + 'Skin.hpp'));
const rel = f => path.relative(root, f).split(path.sep).join('/');

// ---- interface checks (the editor validates fully; these are the ones that would make bad C++) -------------
const LISTS = [
  { key: 'params', kind: 'param', suffix: '_PARAM', enumName: 'ParamId', len: 'PARAMS_LEN' },
  { key: 'inputs', kind: 'input', suffix: '_INPUT', enumName: 'InputId', len: 'INPUTS_LEN' },
  { key: 'outputs', kind: 'output', suffix: '_OUTPUT', enumName: 'OutputId', len: 'OUTPUTS_LEN' },
  { key: 'lights', kind: 'light', suffix: '_LIGHT', enumName: 'LightId', len: 'LIGHTS_LEN' },
];
const BY_KIND = Object.fromEntries(LISTS.map(l => [l.kind, l]));
const errors = [], warnings = [];
const groups = {};
for (const l of LISTS) {
  groups[l.kind] = new Map();
  for (const g of skin.interface[l.key] || []) {
    if (!/^[A-Z][A-Z0-9_]*$/.test(g.id)) errors.push(l.key + '.' + g.id + ': not an enum stem');
    if (groups[l.kind].has(g.id)) errors.push(l.key + ': duplicate id ' + g.id);
    const n = g.count ?? 1;
    if (!Number.isInteger(n) || n < 1) errors.push(l.key + '.' + g.id + ': bad count ' + g.count);
    if (g.names && g.names.length !== n) errors.push(l.key + '.' + g.id + ': ' + g.names.length + ' names for count ' + n);
    groups[l.kind].set(g.id, g);
  }
}
const placed = new Set();
const ref = (kind, id, index, where) => {
  const g = groups[kind].get(id);
  if (!g) return errors.push(where + ': no ' + BY_KIND[kind].key + ' entry ' + id);
  if ((index ?? 0) >= (g.count ?? 1)) errors.push(where + ': index ' + index + ' out of range');
  const k = kind + ':' + id + '[' + (index ?? 0) + ']';
  if (placed.has(k)) errors.push(where + ': ' + k + ' placed twice');
  placed.add(k);
};
skin.widgets.forEach((w, i) => {
  const where = 'widgets[' + i + '] ' + w.type + ':' + w.id;
  if (w.type === 'display') {
    if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(w.widget)) errors.push(where + ': display class "' + w.widget + '" is not a C++ identifier');
    return;
  }
  ref(w.type, w.id, w.index, where);
  if (w.light) ref('light', w.light.id, w.light.index ?? w.index, where + ' light');
  if (w.rotation) warnings.push(where + ': rotation is ignored (Rack widgets do not rotate)');
});
for (const l of LISTS)
  for (const g of groups[l.kind].values())
    for (let k = 0; k < (g.count ?? 1); k++)
      if (!placed.has(l.kind + ':' + g.id + '[' + k + ']')) warnings.push(l.key + '.' + g.id + '[' + k + '] is not on the panel (configured but not placed)');
if (errors.length) fail(errors.length + ' error(s) in ' + rel(skinPath) + ':\n  ' + errors.join('\n  '));

// ---- the published record ------------------------------------------------------------------------------------
const pub = skin.interface.published || {};
const lockPath = skinPath.replace(/\.skin\.json$/, '') + '.published.json';
const lock = fs.existsSync(lockPath) ? JSON.parse(fs.readFileSync(lockPath, 'utf8')) : null;
const frozenNow = Object.fromEntries(LISTS.map(l => [l.key, (skin.interface[l.key] || []).slice(0, pub[l.key] || 0).map(g => [g.id, g.count ?? 1])]));
if (lock) {
  const broken = [];
  for (const l of LISTS) {
    (lock[l.key] || []).forEach(([id, count], i) => {
      const g = (skin.interface[l.key] || [])[i];
      if (!g || g.id !== id || (g.count ?? 1) !== count)
        broken.push(l.key + '[' + i + '] was published (' + (lock.version || '?') + ') as ' + id + ' x' + count + ', now ' + (g ? g.id + ' x' + (g.count ?? 1) : 'missing'));
      else if (i >= (pub[l.key] || 0)) broken.push(l.key + '[' + i + '] ' + id + ' is published but the skin no longer marks it so');
    });
  }
  if (broken.length) fail('the skin breaks the published interface, so saved patches would break:\n  ' + broken.join('\n  ') +
    '\nPublished entries can never change. Append new ones instead.');
}
// [id, count] per published group, in enum order. Written by this tool; never edit by hand.
const lockText = '{\n  "version": ' + JSON.stringify(pub.version ?? null) + ',\n' +
  LISTS.map(l => '  "' + l.key + '": [' + frozenNow[l.key].map(e => JSON.stringify(e).replace(',', ', ')).join(', ') + ']').join(',\n') + '\n}\n';

// ---- C++ helpers ---------------------------------------------------------------------------------------------
const f = v => (Number.isInteger(v) ? v.toFixed(1) : String(v)) + 'f';
const cstr = s => JSON.stringify(String(s));
const hex = h => {
  const m = /^#([0-9a-fA-F]{2})([0-9a-fA-F]{2})([0-9a-fA-F]{2})([0-9a-fA-F]{2})?$/.exec(h);
  if (!m) fail('not a colour: ' + h);
  const b = m.slice(1, 4).map(x => '0x' + x.toLowerCase()).join(', ');
  return m[4] ? 'nvgRGBA(' + b + ', 0x' + m[4].toLowerCase() + ')' : 'nvgRGB(' + b + ')';
};
const KEYWORDS = new Set('alignas alignof and asm auto bool break case catch char class const constexpr continue decltype default delete do double else enum explicit export extern false float for friend goto if inline int long mutable namespace new noexcept not nullptr operator or private protected public register return short signed sizeof static struct switch template this throw true try typedef typeid typename union unsigned using virtual void volatile while xor'.split(' '));
const ident = s => { const id = s.replace(/[^A-Za-z0-9_]/g, '_').replace(/^(\d)/, '_$1'); return KEYWORDS.has(id) ? id + '_' : id; };
const colors = skin.theme?.colors || {};
const fonts = skin.theme?.fonts || {};
const nameOf = (g, k) => g.names ? g.names[k] : (g.name ?? '').replace(/\{n\}/g, String(k + 1)).replace(/\{i\}/g, String(k));
const E = (l, g, k) => g.id + l.suffix + ((g.count ?? 1) > 1 ? ' + ' + k : '');
const T = slug + 'Theme', S = slug + 'Skin';

// Light colour -> C++ light class. Stock names use Rack's; theme refs and hex get generated classes.
const STOCK = { red: 'RedLight', green: 'GreenLight', yellow: 'YellowLight', blue: 'BlueLight', white: 'WhiteLight' };
const lightClasses = new Map(); // class name -> colour expression
function lightClass(c) {
  if (!c) return 'WhiteLight';
  if (STOCK[c]) return STOCK[c];
  if (c.startsWith('@')) {
    const name = c.slice(1);
    if (!(name in colors)) fail('unknown theme colour ' + c);
    const cls = slug + 'Light_' + ident(name);
    lightClasses.set(cls, T + '::' + ident(name) + '()');
    return cls;
  }
  const cls = slug + 'Light_' + c.slice(1).toLowerCase();
  lightClasses.set(cls, hex(c));
  return cls;
}
const SIMPLE = { small: 'SmallSimpleLight', medium: 'MediumSimpleLight', large: 'LargeSimpleLight' };
const LIGHT_WIDGET = { tiny: 'TinyLight', small: 'SmallLight', medium: 'MediumLight', large: 'LargeLight' };

// ---- emit -------------------------------------------------------------------------------------------------------
const W = skin.module.hp * 5.08;
const o = [];
const p = s => o.push(s);
p('// GENERATED by tools/gen_skin.mjs from ' + rel(skinPath) + ' - do not edit by hand.');
p('// Edit the skin in rack-skin-editor, then: node tools/gen_skin.mjs ' + rel(skinPath));
p('//');
p('// Use it from the module source:');
p('//   struct ' + slug + ' : Module, ' + S + ' { ' + slug + '() { configure(this); } ... };');
p('//   struct ' + slug + 'Widget : ModuleWidget { ... ' + S + '::addWidgets(this, module); ... };');
p('// or, while the module still has hand-written enums, check they match:');
p('//   static_assert(' + S + '::SameInterface<' + slug + '>::ok, "");');
p('#pragma once');
p('#include "plugin.hpp"');
p('');
p('// ' + skin.module.name + (skin.module.description ? ': ' + skin.module.description : '') + '. ' + skin.module.hp + ' HP (' + +W.toFixed(2) + ' x 128.5 mm).');
p('namespace ' + T + ' {');
for (const [name, c] of Object.entries(colors)) p('inline NVGcolor ' + ident(name) + '() { return ' + hex(c) + '; }');
for (const [key, file] of Object.entries(fonts))
  p('inline std::shared_ptr<window::Font> ' + ident(key) + 'Font() { return APP->window->loadFont(asset::plugin(pluginInstance, ' + cstr(file) + ')); }');
p('} // namespace ' + T);
p('');

// placement first (it registers light classes), emitted after them
const place = [];
const pl = s => place.push('\t\t' + s);
for (const w of skin.widgets) {
  if (w.note) pl('// ' + w.note.replace(/\n/g, ' '));
  const pos = 'mm2px(Vec(' + f(w.x) + ', ' + f(w.y) + '))';
  if (w.type === 'display') {
    pl('w->add' + w.widget + '(' + (w.index ?? 0) + ', math::Rect(' + pos + ', mm2px(Vec(' + f(w.w) + ', ' + f(w.h) + '))));');
    continue;
  }
  const l = BY_KIND[w.type], g = groups[w.type].get(w.id), k = w.index ?? 0;
  if (w.type === 'param' && w.light) {
    const lg = groups.light.get(w.light.id), lk = w.light.index ?? k;
    const lc = SIMPLE[w.light.size || 'medium'] + '<' + lightClass(w.light.color) + '>';
    pl('w->addParam(createLightParamCentered<' + w.widget + '<' + lc + '>>(' + pos + ', m, ' + E(l, g, k) + ', ' + E(BY_KIND.light, lg, lk) + '));');
  } else if (w.type === 'param') pl('w->addParam(createParamCentered<' + w.widget + '>(' + pos + ', m, ' + E(l, g, k) + '));');
  else if (w.type === 'input') pl('w->addInput(createInputCentered<' + w.widget + '>(' + pos + ', m, ' + E(l, g, k) + '));');
  else if (w.type === 'output') pl('w->addOutput(createOutputCentered<' + w.widget + '>(' + pos + ', m, ' + E(l, g, k) + '));');
  else {
    const cls = /^(Tiny|Small|Medium|Large)Light$/.test(w.widget) ? w.widget : LIGHT_WIDGET[w.size || 'medium'];
    pl('w->addChild(createLightCentered<' + cls + '<' + lightClass(w.color) + '>>(' + pos + ', m, ' + E(l, g, k) + '));');
  }
}

for (const [cls, col] of lightClasses) {
  p('struct ' + cls + ' : GrayModuleLightWidget {');
  p('\t' + cls + '() { addBaseColor(' + col + '); }');
  p('};');
}
if (lightClasses.size) p('');

p('struct ' + S + ' {');
p('\tstatic const int HP = ' + skin.module.hp + ';');
p('');
p('\t// Enum order is patch-file order: append only. Entries before published[] shipped in ' + (pub.version ?? 'no release yet') + '.');
for (const l of LISTS) {
  p('\tenum ' + l.enumName + ' {');
  (skin.interface[l.key] || []).forEach((g, i) => {
    const frozen = i < (pub[l.key] || 0);
    const n = g.count ?? 1;
    p('\t\t' + (n > 1 ? 'ENUMS(' + g.id + l.suffix + ', ' + n + ')' : g.id + l.suffix) + ',' + (frozen ? '' : ' // unpublished'));
  });
  p('\t\t' + l.len);
  p('\t};');
}
p('');
p('\t// Every config* call, with the tooltip names from the skin. Call from the module constructor.');
p('\tstatic void configure(Module* m) {');
p('\t\tm->config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);');
for (const l of LISTS) {
  for (const g of skin.interface[l.key] || []) {
    const c = g.config;
    for (let k = 0; k < (g.count ?? 1); k++) {
      const e = E(l, g, k), name = cstr(nameOf(g, k));
      let line;
      if (l.kind === 'param') {
        if (!c || c.type === 'param') {
          const a = [e, f(c?.min ?? 0), f(c?.max ?? 1), f(c?.default ?? 0), name];
          const tail = [cstr(c?.unit ?? ''), f(c?.displayBase ?? 0), f(c?.displayMultiplier ?? 1), f(c?.displayOffset ?? 0)];
          const defaults = [cstr(''), f(0), f(1), f(0)];
          while (tail.length && tail[tail.length - 1] === defaults[tail.length - 1]) tail.pop();
          line = 'm->configParam(' + [...a, ...tail].join(', ') + ')' + (c?.snap ? '->snapEnabled = true' : '');
        } else if (c.type === 'switch') {
          line = 'm->configSwitch(' + [e, f(c.min ?? 0), f(c.max ?? 1), f(c.default ?? 0), name, '{' + (c.labels || []).map(cstr).join(', ') + '}'].join(', ') + ')';
        } else line = 'm->configButton(' + e + ', ' + name + ')';
      } else if (l.kind === 'input') line = 'm->configInput(' + e + ', ' + name + ')';
      else if (l.kind === 'output') line = 'm->configOutput(' + e + ', ' + name + ')';
      else line = 'm->configLight(' + e + ', ' + name + ')';
      if (g.description) line += '->description = ' + cstr(g.description);
      p('\t\t' + line + ';');
    }
  }
}
p('\t}');
p('');
p('\t// Places every control. W is the module widget type; it defines add<DisplayClass>(int index, math::Rect box).');
p('\ttemplate <class W>');
p('\tstatic void addWidgets(W* w, Module* m) {');
o.push(...place);
p('\t}');
p('');
p('\t// Compile-time check that module M\'s own enums match the skin: static_assert(' + S + '::SameInterface<M>::ok, "");');
p('\ttemplate <class M>');
p('\tstruct SameInterface {');
for (const l of LISTS) {
  for (const g of skin.interface[l.key] || []) {
    const e = g.id + l.suffix;
    p('\t\tstatic_assert(int(M::' + e + ') == int(' + e + '), "' + e + ' differs from the skin");');
  }
  p('\t\tstatic_assert(int(M::' + l.len + ') == int(' + l.len + '), "' + l.len + ' differs from the skin");');
}
p('\t\tstatic const bool ok = true;');
p('\t};');
p('};');

if (skin.artwork?.runtimeLabels !== false && (skin.labels || []).length) {
  const firstFont = Object.keys(fonts)[0];
  if (!firstFont) warnings.push('labels need a theme font; none defined, so no label widget');
  else {
    p('');
    p('// Panel text (Rack does not render SVG <text>). Add it after setPanel(): it draws over the artwork.');
    p('struct ' + slug + 'SkinLabels : Widget {');
    p('\tvoid draw(const DrawArgs& args) override {');
    const used = [...new Set(skin.labels.map(l => l.font || firstFont))];
    const fv = k => 'font_' + ident(k);
    for (const k of used) p('\t\tstd::shared_ptr<window::Font> ' + fv(k) + ' = ' + T + '::' + ident(k) + 'Font();');
    p('\t\tif (' + used.map(k => '!' + fv(k)).join(' || ') + ')');
    p('\t\t\treturn;');
    const ALIGN = { left: 'NVG_ALIGN_LEFT', center: 'NVG_ALIGN_CENTER', right: 'NVG_ALIGN_RIGHT' };
    for (const l of skin.labels) {
      const col = !l.color ? 'nvgRGB(0xff, 0xff, 0xff)' : l.color.startsWith('@') ? T + '::' + ident(l.color.slice(1)) + '()' : STOCK[l.color] ? 'nvgRGB(0xff, 0xff, 0xff)' : hex(l.color);
      p('\t\tdrawText(args.vg, ' + [fv(l.font || firstFont), f(l.x), f(l.y), cstr(l.text), f(l.size ?? 3.048), col, ALIGN[l.align || 'center'], f(l.letterSpacing ?? 0)].join(', ') + ');');
    }
    p('\t}');
    p('');
    p('\t// Text vertically centred at (xmm, ymm); size and spacing in mm.');
    p('\tstatic void drawText(NVGcontext* vg, const std::shared_ptr<window::Font>& font, float xmm, float ymm, const char* s, float sizeMm, NVGcolor col, int align, float spacingMm) {');
    p('\t\tnvgFontFaceId(vg, font->handle);');
    p('\t\tnvgFontSize(vg, mm2px(sizeMm));');
    p('\t\tnvgTextLetterSpacing(vg, mm2px(spacingMm));');
    p('\t\tnvgFillColor(vg, col);');
    p('\t\tnvgTextAlign(vg, align | NVG_ALIGN_MIDDLE);');
    p('\t\tVec pos = mm2px(Vec(xmm, ymm));');
    p('\t\tnvgText(vg, pos.x, pos.y, s, NULL);');
    p('\t}');
    p('};');
  }
}
const header = o.join('\n') + '\n';

// ---- write / check ------------------------------------------------------------------------------------------------
for (const w of warnings) console.warn('warning: ' + w);
const same = (file, text) => fs.existsSync(file) && fs.readFileSync(file, 'utf8') === text;
if (checkOnly) {
  const stale = [[outPath, header], [lockPath, lockText]].filter(([file, text]) => !same(file, text)).map(([file]) => rel(file));
  if (stale.length) fail('out of date: ' + stale.join(', ') + ' (run node tools/gen_skin.mjs ' + rel(skinPath) + ')');
  console.log(rel(outPath) + ': up to date');
  process.exit(0);
}
fs.mkdirSync(path.dirname(outPath), { recursive: true });
fs.writeFileSync(outPath, header);
console.log('wrote ' + rel(outPath));
if (!same(lockPath, lockText)) {
  fs.writeFileSync(lockPath, lockText);
  console.log((lock ? 'updated ' : 'wrote ') + rel(lockPath) + ' (published ' + (pub.version ?? 'nothing yet') + ')');
}
