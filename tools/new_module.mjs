#!/usr/bin/env node
// Scaffolds a new module in the Ljomi Systems plugin, ready to build:
//   node tools/new_module.mjs <Slug> [--name="Display Name"] [--hp=10] [--desc="One line"] [--tags=Tag1,Tag2] [--dry-run]
// Creates src/<slug>/<Slug>.cpp, res/<Slug>.svg and docs/<Slug>.md, registers the model in src/plugin.hpp and
// src/plugin.cpp, and appends the module to plugin.json. Then: sh build.sh devinstall, and the module is in Rack.
//
// VCV Library rules this enforces: module slugs are permanent once published, may only use A-Z a-z 0-9 _ -,
// and must not repeat any part of the plugin slug/name ("Ljomi", "Systems").
// Tags must come from Rack's tag list (https://vcvrack.com/manual/Manifest#modules-tags); Rack warns on unknown ones.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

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
};
for (const f of Object.values(files)) if (fs.existsSync(f)) fail(path.relative(root, f) + ' already exists.');

const W = +(hp * 5.08).toFixed(2), H = 128.5;

// ---- module source --------------------------------------------------------
const cpp = `#include "plugin.hpp"
#include "common/Brand.hpp"

// ${name}${desc ? ': ' + desc : ''}
// Panel: res/${slug}.svg, ${hp} HP (${W} x ${H} mm). Positions below are in mm from the panel's top left.
// Panel text is drawn at runtime (Rack's SVG renderer ignores <text>); see src/common/Brand.hpp.

struct ${slug} : Module {
	// Append new IDs at the end of each enum and never reorder or remove them: patches save controls by index.
	enum ParamId { PARAMS_LEN };
	enum InputId { INPUTS_LEN };
	enum OutputId { OUTPUTS_LEN };
	enum LightId { LIGHTS_LEN };

	${slug}() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
	}

	void process(const ProcessArgs& args) override {
	}
};

struct ${slug}Labels : Widget {
	void draw(const DrawArgs& args) override {
		brand::header(args.vg, "${name.toUpperCase().replace(/"/g, '\\"')}", ${W}f);
	}
};

struct ${slug}Widget : ModuleWidget {
	${slug}Widget(${slug}* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/${slug}.svg")));

		${slug}Labels* labels = new ${slug}Labels;
		labels->box.size = box.size;
		addChild(labels);

		// e.g. addParam(createParamCentered<RoundSmallBlackKnob>(mm2px(Vec(x, y)), module, ${slug}::SOME_PARAM));
	}
};

Model* model${slug} = createModel<${slug}, ${slug}Widget>("${slug}");
`;

// ---- panel: house colours, no text (labels are drawn in code) ---------------
const svg = `<?xml version="1.0" encoding="utf-8"?>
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

const writes = [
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
if (!dry) {
  console.log('\nNext: draw res/' + slug + '.svg (node tools/check_panel.mjs lints it), add controls in src/' + dir + '/' + slug + '.cpp,');
  console.log('then sh build.sh devinstall. Before publishing: bump "version" in plugin.json (a new module = minor bump).');
}
