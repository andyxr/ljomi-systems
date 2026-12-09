# Rekja

Load an image. A scan line sweeps across it, and every edge it crosses becomes a voice: pitch from the crossing's
height, a gate while the edge stays under the scan line, a trigger when a new edge arrives. The topmost crossing
(the image's skyline) also drives a set of mono outputs.

Edges are found with Canny edge detection (as in the Scanline app) and traced into lines; edges within 15 degrees
of the scan direction never sound.

## Screen

Click it to load an image (PNG, JPEG, BMP, GIF, TGA). It shows the image, its edge lines, the scan line, a dot
for each sounding voice and a ring on the top line.

## Controls

| Control | |
|---|---|
| PLAY | Run / stop the scan (latching). Stopped = all gates low. |
| RESET | Back to the start of the scan. |
| QUANT | On: pitches snap to the scale (context menu). Off: they glide along the lines. |
| DIR | Scan direction: left to right, right to left, top to bottom, bottom to top. Vertical scans read pitch from left (low) to right (high). |
| RATE | Scan length: 0.25 s to 128 s free running; with a clock patched, 1/4 to 128 beats. |
| SENS | Edge sensitivity. 50% = Scanline's defaults; turn up for faint edges, down for only the strongest. The image is re-traced when the knob rests. |
| RANGE | Octaves spanned by the image's height (1 to 8). |
| OFFS | Pitch at the bottom of the image (-4 to +4 V). |
| MERGE | Crossings closer than this (% of the image height) become one, at their middle: a drawn stroke has two edges. |

## Inputs

| Jack | |
|---|---|
| CLOCK | Sets the tempo; RATE then counts beats (PPQN in the context menu) and the scan locks to the pulses. |
| RESET | Trigger: back to the start (the next clock pulse is beat 1). |
| PLAY | Trigger: toggles PLAY. |
| PHASE | 0-10 V positions the scan directly (overrides RATE and CLOCK); a wrap from 10 to 0 V fires EOC. |

## Outputs

| Jack | |
|---|---|
| POLY V/OCT, GATE, TRIG | One channel per voice (context menu: 1-16). A voice keeps its channel while its line stays under the scan; its pitch holds after the gate drops. Triggers are 1 ms. |
| TOP LINE V/OCT, GATE, TRIG | The highest crossing. TRIG fires when the top line changes to a different edge. |
| POS | Scan progress, 0-10 V. |
| EOC | 1 ms pulse at the end of each scan. |

## Context menu

Load / clear image, poly voices (1-16), scale and root (for QUANT), clock PPQN, show image, show edge lines.
The image path is saved in the patch (the image itself is not).
