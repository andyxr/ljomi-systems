#!/usr/bin/env node
// Scaffolds a new module in the Ljomi Systems plugin, starting from a skin, ready to build:
//   node tools/new_module.mjs <Slug> [--name="Display Name"] [--hp=10] [--desc="One line"] [--tags=Tag1,Tag2] [--dry-run]
// Creates design/<slug>/<Slug>.skin.json (the panel: interface, placement, theme, labels), generates
// src/<slug>/<Slug>Skin.hpp from it (tools/gen_skin.mjs), and writes src/<slug>/<Slug>.cpp using that header, plus
// res/<Slug>.svg (copied from tools/templates/<hp>hp.svg when there is one, else a plain panel) and
// docs/<Slug>.md. Registers the model in src/plugin.hpp and src/plugin.cpp and appends it to
// plugin.json. Then: sh build.sh devinstall, and the (empty) module is in Rack.
//
// Designing the panel: open this repo's root folder in rack-skin-editor, edit design/<slug>/<Slug>.skin.json, then
// node tools/gen_skin.mjs design/<slug>/<Slug>.skin.json and rebuild. Only process() and display drawing are hand-written.
//
// VCV Library rules this enforces: module slugs are permanent once published, may only use A-Z a-z 0-9 _ -,
// and must not repeat any part of the plugin slug/name ("Ljomi", "Systems").
// Tags must come from Rack's tag list (https://vcvrack.com/manual/Manifest#modules-tags); Rack warns on unknown ones.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { execFileSync } from 'node:child_process';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const args = process.argv.slice(2);
const opt = (k) => { const a = args.find(x => x.startsWith('--' + k + '=')); return a && a.slice(k.length + 3); };
const dry = args.includes('--dry-run');
const slug = args.find(a => !a.startsWith('--'));

function fail(msg) {
  console.error('new_module: ' + msg);
  process.exit(1);
}
if (!slug) fail('usage: node tools/new_module.mjs <Slug> [--name=..] [--hp=10] [--desc=..] [--tags=A,B] [--dry-run]');
if (!/^[A-Za-z][A-Za-z0-9_]*$/.test(slug)) fail('slug must start with a letter and use only letters, digits and _ (it also names the C++ struct).');
if (/ljomi|systems/i.test(slug)) fail('slug must not repeat part of the plugin slug/name (VCV Library rule).');
const name = opt('name') || slug;
if (/ljomi|systems/i.test(name)) fail('name must not repeat part of the plugin name (VCV Library rule).');
const hp = +(opt('hp') || 10);
if (!Number.isInteger(hp) || hp < 3 || hp > 84) fail('--hp must be a whole number of HP (3..84).');
const desc = opt('desc') || '';
const tags = (opt('tags') || '').split(',').map(s => s.trim()).filter(Boolean);
const dir = slug.toLowerCase();

const manifestPath = path.join(root, 'plugin.json');
const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
if (manifest.modules.some(m => m.slug.toLowerCase() === slug.toLowerCase())) fail('plugin.json already has a module "' + slug + '".');
const files = {
  cpp: path.join(root, 'src', dir, slug + '.cpp'),
  svg: path.join(root, 'res', slug + '.svg'),
  doc: path.join(root, 'docs', slug + '.md'),
  skin: path.join(root, 'design', dir, slug + '.skin.json'),
};
const skinHeader = path.join(root, 'src', dir, slug + 'Skin.hpp');
if (fs.existsSync(skinHeader)) fail(path.relative(root, skinHeader) + ' already exists.');
for (const f of Object.values(files)) if (fs.existsSync(f)) fail(path.relative(root, f) + ' already exists.');

const W = +(hp * 5.08).toFixed(2), H = 128.5;

// ---- skin: the house theme (src/common/Brand.hpp) and the title/byline brand::header() draws --------------
// Sizes are mm (NanoVG px x 25.4 / 75). brand::header() shrinks the title to fit narrow panels; here that's static.
const px = v => +(v * 25.4 / 75).toFixed(3);
const title = name.toUpperCase();
const titleSize = Math.min(px(13), +((W - 3) / (title.length * 0.75)).toFixed(3)); // ~0.75 em per capital in Unbounded
const skin = {
  specVersion: 1,
  module: { slug, name, hp, ...(desc ? { description: desc } : {}), ...(tags.length ? { tags } : {}) },
  artwork: { src: '../../res/' + slug + '.svg', runtimeLabels: true },
  theme: {
    fonts: { display: 'res/fonts/Unbounded-Light.ttf', text: 'res/fonts/HankenGrotesk-Medium.ttf' },
    colors: { accent: '#9ee4aa', dim: '#8b9db3', byline: '#5f9aa6', screenFill: '#080f1e', screenEdge: '#24445a' },
  },
  interface: { params: [], inputs: [], outputs: [], lights: [] },
  widgets: [],
  labels: [
    { text: title, x: W / 2, y: 7.5, size: titleSize, font: 'display', color: '@accent' },
    { text: 'LJOMI SYSTEMS', x: W / 2, y: 13.6, size: px(7), font: 'text', color: '@byline', letterSpacing: px(1.5) },
  ],
  editor: { grid: 0.5, snap: true },
};

// ---- module source: everything describing the panel comes from the generated <Slug>Skin.hpp --------------------
const cpp = `#include "plugin.hpp"
#include "common/Brand.hpp"
#include "${slug}Skin.hpp"

// ${name}${desc ? ': ' + desc : ''}
// Panel: design/${dir}/${slug}.skin.json (edit it in rack-skin-editor), ${hp} HP. Its enums, config calls, control
// placement, theme and labels are generated into ${slug}Skin.hpp:
//   node tools/gen_skin.mjs design/${dir}/${slug}.skin.json
// Enum order is patch-file order. The editor appends new entries and gen_skin refuses to change published ones.

struct ${slug} : Module, ${slug}Skin {
	${slug}() {
		configure(this);
	}

	void process(const ProcessArgs& args) override {
	}
};

struct ${slug}Widget : ModuleWidget {
	${slug}Widget(${slug}* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/${slug}.svg")));
		brand::addScrews(this);

		// Panel text from the skin (Rack's SVG renderer ignores <text>).
		${slug}SkinLabels* labels = new ${slug}SkinLabels;
		labels->box.size = box.size;
		addChild(labels);

		${slug}Skin::addWidgets(this, module);
	}

	// Each display (code-drawn screen) in the skin is placed through a method named after its class, e.g.
	//   void addScopeDisplay(int index, math::Rect box) { ScopeDisplay* d = new ScopeDisplay; d->box = box; addChild(d); }
	// (draw it with brand::screen() from src/common/Brand.hpp).
};

Model* model${slug} = createModel<${slug}, ${slug}Widget>("${slug}");
`;

// ---- panel: tools/templates/<hp>hp.svg if there is one, else a plain panel in the house colours.
// No text either way: labels are drawn in code.
const templateRel = 'tools/templates/' + hp + 'hp.svg';
const templatePath = path.join(root, templateRel);
const useTemplate = fs.existsSync(templatePath);

// The root <svg>'s width/height in mm (unitless = px at Rack's 75 DPI; falls back to the viewBox).
function svgSizeMm(text) {
  const tag = (text.match(/<svg\b[^>]*>/) || [''])[0];
  const attr = k => (tag.match(new RegExp('\\s' + k + '\\s*=\\s*"([^"]*)"')) || [])[1];
  const mm = v => {
    const m = v && /^\s*([\d.]+)\s*(mm|cm|in|px|pt)?\s*$/.exec(v);
    if (!m) return null;
    const n = parseFloat(m[1]);
    return { mm: n, cm: n * 10, in: n * 25.4, pt: n * 25.4 / 72 }[m[2]] ?? n * 25.4 / 75;
  };
  const vb = (attr('viewBox') || '').trim().split(/[\s,]+/).map(Number);
  return {
    w: mm(attr('width')) ?? (vb.length === 4 ? vb[2] * 25.4 / 75 : null),
    h: mm(attr('height')) ?? (vb.length === 4 ? vb[3] * 25.4 / 75 : null),
  };
}

let svg;
if (useTemplate) {
  svg = fs.readFileSync(templatePath, 'utf8');
  const { w, h } = svgSizeMm(svg);
  if (w == null || Math.abs(w - W) > 0.05 || h == null || Math.abs(h - H) > 0.05)
    fail(templateRel + ' is ' + (w == null || h == null ? 'of unknown size' : +w.toFixed(2) + ' x ' + +h.toFixed(2) + ' mm')
      + ', but ' + hp + ' HP is ' + W + ' x ' + H + ' mm. Fix its width/height (and viewBox).');
} else svg = `<?xml version="1.0" encoding="utf-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${W}mm" height="${H}mm" viewBox="0 0 ${W} ${H}">
  <rect x="0" y="0" width="${W}" height="${H}" fill="#0b1427"/>
  <rect x="0" y="0" width="${W}" height="16" fill="#08101f"/>
  <rect x="0" y="0" width="${W}" height="1.2" fill="#9ee4aa"/>
</svg>
`;

const doc = `# ${name}

${desc || 'TODO: what it does.'}

## Controls

TODO

## Context menu

TODO
`;

// ---- registration ---------------------------------------------------------
const hppPath = path.join(root, 'src/plugin.hpp'), cppPath = path.join(root, 'src/plugin.cpp');
const insertAfterLast = (text, re, line) => {
  const ms = [...text.matchAll(re)];
  if (!ms.length) fail('could not find where to register the model (' + re + ').');
  const m = ms[ms.length - 1], at = m.index + m[0].length;
  return text.slice(0, at) + '\n' + line + text.slice(at);
};
const hpp = insertAfterLast(fs.readFileSync(hppPath, 'utf8'), /^extern Model\* model\w+;$/gm, 'extern Model* model' + slug + ';');
const pcpp = insertAfterLast(fs.readFileSync(cppPath, 'utf8'), /^\tp->addModel\(model\w+\);$/gm, '\tp->addModel(model' + slug + ');');
const entry = { slug, name, description: desc, tags };
if (manifest.manualUrl) entry.manualUrl = manifest.sourceUrl.replace(/\/$/, '') + '/blob/main/docs/' + slug + '.md';
manifest.modules.push(entry);

console.log(useTemplate
  ? 'panel: ' + templateRel
  : 'panel: no ' + templateRel + ', using the plain panel');

const writes = [
  [files.skin, JSON.stringify(skin, null, 2) + '\n'],
  [files.cpp, cpp], [files.svg, svg], [files.doc, doc],
  [hppPath, hpp], [cppPath, pcpp], [manifestPath, JSON.stringify(manifest, null, 2) + '\n'],
];
for (const [f, text] of writes) {
  if (dry) {
    console.log('--- ' + path.relative(root, f) + '\n' + text);
    continue;
  }
  fs.mkdirSync(path.dirname(f), { recursive: true });
  fs.writeFileSync(f, text);
  console.log('wrote ' + path.relative(root, f));
}
const skinRel = 'design/' + dir + '/' + slug + '.skin.json';
if (dry) {
  console.log('--- then: node tools/gen_skin.mjs ' + skinRel + ' (writes src/' + dir + '/' + slug + 'Skin.hpp)');
} else {
  execFileSync(process.execPath, [path.join(root, 'tools/gen_skin.mjs'), files.skin], { cwd: root, stdio: 'inherit' });
  if (useTemplate) {
    try { execFileSync(process.execPath, [path.join(root, 'tools/check_panel.mjs'), files.svg], { cwd: root, stdio: 'inherit' }); }
    catch { console.warn('new_module: the panel template has problems (above); fix ' + templateRel + ' too.'); }
  }
  console.log('\nNext:');
  console.log('  1. Draw res/' + slug + '.svg (node tools/check_panel.mjs lints it; add --fix after saving from SVG-Edit).');
  console.log('  2. Open this folder in rack-skin-editor and design ' + skinRel + ': controls, names, config, labels.');
  console.log('  3. node tools/gen_skin.mjs ' + skinRel + '   (after every skin change)');
  console.log('  4. Write process() in src/' + dir + '/' + slug + '.cpp, then sh build.sh devinstall.');
  console.log('Before publishing: mark the interface published in the editor, regenerate, and bump "version" in plugin.json');
  console.log('(a new module = minor bump).');
}
