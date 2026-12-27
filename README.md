# Ljomi Systems

Modules for VCV Rack 2 by [Ljomi Systems](https://ljomi-systems.com).

## Modules

| Module | What it does | Manual |
|---|---|---|
| **Tracker** | Six-lane stem player with Traktor-style Flux effects: roll, reverse, tape stop and stutter that drop back exactly in time | [docs/Tracker.md](docs/Tracker.md) |
| **Vol** | Six synced stems driven by one gate input: each gate plays an effect on a random lane that would actually be heard, then drops back in time | [docs/Vol.md](docs/Vol.md) |
| **Rekja** | Image scanner: a scan line sweeps across a picture and every edge it crosses becomes a voice, with poly V/oct, gate and trigger outputs plus a mono line for the skyline | [docs/Rekja.md](docs/Rekja.md) |

### Tracker

![Tracker panel](docs/images/tracker/panel.png)

### Vol

![Vol panel](docs/images/vol/panel.png)

### Rekja

![Rekja panel](docs/images/rekja/panel.png)

## Design your own panels with Rackwright

We lay out these modules' panels in [Rackwright](https://github.com/andyxr/rackwright), our free, open-source panel editor for VCV Rack. If you build modules too, it can save you from typing knob and jack coordinates by hand.

Start from your own artwork, then drag Rack's knobs, jacks and switches (or your plugin's own) onto it. Smart guides snap them into line and show the gaps in mm, and Preview lets you turn the controls and see the values your code will read before you write any.

[![The Rackwright editor, with the component palette on the left, a module panel in the middle and the inspector on the right](https://raw.githubusercontent.com/andyxr/rackwright/HEAD/docs/img/editor-select-jack.png)](https://andyxr.github.io/rackwright/new-module-guide.html)

[Get Rackwright](https://github.com/andyxr/rackwright) · [Read the guide](https://andyxr.github.io/rackwright/new-module-guide.html) · [Watch the tutorials](https://www.youtube.com/playlist?list=PLbsFbDutvfoM)

## Development

### Building

The same commands work on Windows and macOS. `dep/` and `build/` are not in git, so each machine keeps its own SDK and objects; move work between machines with git, not by sharing one working folder.

1. Install the toolchain.
   - Windows: install [MSYS2](https://www.msys2.org/), then in an MSYS2 shell: `pacman -S --needed make zip unzip jq python mingw-w64-x86_64-gcc`
   - macOS: install the Xcode command line tools (`xcode-select --install`), then `brew install jq zstd node`
2. Download the Rack 2 SDK for your platform and unzip it to `dep/Rack-SDK`.
   - Windows: https://vcvrack.com/downloads/Rack-SDK-latest-win-x64.zip
   - macOS (Apple Silicon): `mkdir -p dep && cd dep && curl -LO https://vcvrack.com/downloads/Rack-SDK-latest-mac-arm64.zip && unzip Rack-SDK-latest-mac-arm64.zip`. Use `mac-x64` on an Intel Mac. Downloading with curl keeps Gatekeeper from quarantining the SDK's library.
3. From the repo root (PowerShell or Git Bash on Windows, Terminal on macOS):
   - `sh build.sh`: build `plugin.dll` or `plugin.dylib` (every module)
   - `sh build.sh devinstall`: build and copy into your Rack plugins folder (close Rack first)
   - `sh build.sh devrack`: build, install into a separate `Rack2-dev` profile and start Rack on it
   - `sh build.sh test`: offline tests; demo renders go to `tests/out/`

### Adding a module

```
node tools/new_module.mjs Echo --name="Echo" --hp=10 --desc="One-line description" --tags=Delay
```

This creates `src/echo/Echo.cpp` (module, widget and runtime title in the house style), a `res/Echo.svg` panel of
the right width (from `tools/templates/<hp>hp.svg` if there is one, else plain) and `docs/Echo.md`, registers the model in `src/plugin.hpp`/`plugin.cpp` and adds it to
`plugin.json`. It builds as is. Module slugs are permanent once published and must not repeat "Ljomi" or "Systems"
(VCV Library rule); the script checks both. Add a row to the table above.

To publish: bump `version` in `plugin.json` (a new module is a minor bump), push, tag `vX.Y.Z` and comment the commit
hash on the plugin's VCV Library issue.

### Layout

One folder per module, shared code in `common`:

- `plugin.json`: the plugin manifest, one entry per module
- `src/plugin.cpp`, `src/plugin.hpp`: register every module
- `src/common/`: shared by all modules. `Brand.hpp` holds fonts, colours, runtime panel text and screen frames;
  `dr_wav.h` is [dr_wav](https://github.com/mackron/dr_libs) (public domain / MIT-0)
- `res/<Module>.svg`: panels; `res/fonts/` are shared. `node tools/check_panel.mjs` lints every panel for things Rack
  can't render and for coordinates that aren't in mm; `--fix` restores the mm size after saving from SVG-Edit
- `docs/<Module>.md`: user manuals; images in `docs/images/<module>/`
- `src/tracker/`: Tracker. `FluxEngine.hpp` is the playback/effects engine (no Rack dependency, unit-tested),
  `Chain.hpp` the expander chaining, `Tracker.cpp` the module and widgets
- `src/vol/`: Vol. `VolEngine.hpp` is the look-ahead loudness check and gate routing (no Rack dependency,
  unit-tested), `Vol.cpp` the module and widgets; it reuses Tracker's lane engine from `src/tracker/`
- `src/rekja/`: Rekja. `ScanEngine.hpp` is the edge tracing, scanning and voice allocation (no Rack dependency,
  unit-tested), `Rekja.cpp` the module and screen. `ImageDecode.cpp` wraps
  [stb_image](https://github.com/nothings/stb) (public domain / MIT)
- `tools/tracker/`: Tracker's panel pipeline. `layout.json` is the single source of truth for panel geometry;
  `node tools/tracker/gen_panel.mjs` regenerates `src/tracker/Layout.hpp` and the design template,
  `node tools/tracker/preview_panel.mjs` renders the panel as Rack will show it, and
  `node tools/tracker/skin_to_layout.mjs` copies moves made in Rackwright into `layout.json`
- `design/<module>/<Module>.skin.json`: each module's skin (interface, placement, theme, labels) for Rackwright.
  `node tools/gen_skin.mjs design/vol/Vol.skin.json` regenerates Vol's `src/vol/VolSkin.hpp` (likewise Rekja's
  `src/rekja/RekjaSkin.hpp`); Tracker's skin is a checked description only
- `tools/core/`: the logic of `gen_skin`, `check_panel` and `strip_svg_images`, with no Node imports. The scripts wrap
  it, and Rackwright loads it from this folder to run gen_skin on Save and check_panel on the artwork, so keep
  those files free of `node:` imports
- `design/tracker/`: Tracker's panel design template and re-skinning guide
- `tests/<module>/`: offline tests, all run by `tests/run.sh`

## License

Copyright (C) 2026 Andy Deighton

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. See [LICENSE.txt](LICENSE.txt).

The fonts in `res/fonts/` (Unbounded, Hanken Grotesk) are under the SIL Open Font License; their licence files sit beside them.
