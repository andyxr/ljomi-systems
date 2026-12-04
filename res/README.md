# Mac OS 8 VCV Rack component set

Transparent SVG control artwork inspired by the Mac OS 8 platinum UI: raised bevels, graphite details and soft contact shadows. It lives in `res/components/`, and the classes that use it are registered in `design/components.json`. Run `node tools/gen_skin.mjs --components=design/components.json` to regenerate `src/common/CustomComponents.hpp`.

## Controls (registered in design/components.json)

- Knobs `MacKnobSmall`, `MacKnobMedium`, `MacKnobLarge`, `MacKnobExtraLarge` (14 / 19 / 24.4 / 31 mm): each is a rotating `knob-*-fg.svg` over a stationary `knob-*-bg.svg` scale, with ±135° of travel.
- Latching buttons `MacButtonSmall` … `MacButtonExtraLarge` (6.5 / 10.16 / 13 / 16 mm): `button-*-off.svg` and `button-*-on.svg`, where the on frame has a red cap.
- Jack `MacJack`: `jack-socket.svg`, used for both inputs and outputs.

Rack's drop shadow is turned off for all of them, because the artwork draws its own.

## Panel furniture (not controls)

- `input-jack-surround.svg` and `output-jack-surround.svg`: rectangular plates labelled IN and OUT, drawn behind a jack.
- `waveform-readout.svg`: a scope window with a blank header strip and a graticule.

These are fresh illustrations, not edits of the VCV Rack originals.
