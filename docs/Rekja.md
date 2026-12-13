# Rekja

Turn a picture into melodies: a scan line sweeps across an image, and every edge it crosses becomes a voice.

![Rekja in a patch: an LFO clocks the scan; POLY V/OCT and GATE play a VCO through an envelope](images/rekja/in-use.png)

Load an image and Rekja traces its outlines: horizons, ridges, the rim of a shape. A scan line then sweeps across it.
Wherever the scan line crosses one of those lines, a **voice** sounds. Its pitch comes from the crossing's **height**
(higher in the picture = higher note), it holds a **gate** for as long as that line stays under the scan, and it fires a
**trigger** when a new line arrives. A rolling hillside becomes a gliding phrase, and a skyline becomes a staircase of
notes.

Every voice comes out of the polyphonic **POLY** jacks. The highest crossing, the image's skyline, also has its own mono
**TOP LINE** outputs, which make a ready-made melody or bass line.

## Quick start

1. Add **Rekja** (under **Ljomi Systems** in the module browser) to your patch.
2. Click the screen and pick an image (PNG, JPEG, BMP, GIF or TGA).
3. Patch **POLY V/OCT** into a polyphonic oscillator's V/OCT, and **POLY GATE** into an envelope that sets the
   level of a VCA after it. For a single line, use the **TOP LINE** jacks with a mono voice instead.
4. The scan is already running (PLAY is on): it crosses the image every 8 seconds. Turn **SCAN LEN** to change that,
   or patch a clock into **CLOCK** to lock the scan to your tempo.

## Panel

![Rekja panel](images/rekja/panel.png)

### Screen

Click it to load an image. It shows the picture, the lines Rekja found in it, the scan line and the voices that are
sounding (see [The screen](#the-screen) below).

### Pitch

- **QUANT:** lit, pitches snap to the nearest note of a scale (choose it and its root in the context menu; default
  C major). Unlit, pitches follow the lines smoothly, so a sloping line glides.
- **RANGE** (1 to 8 octaves, default 3): how many octaves the image's height spans.
- **OFFS** (-4 to +4 V, default -1 V): the pitch at the bottom of the image. The top of the image is OFFS + RANGE:
  with the defaults, the bottom is C3 and the top is C6.

### Scan

- **DIR:** which way the scan travels: left to right (default), right to left, top to bottom, bottom to top, or
  **Radar**. For the top-to-bottom and bottom-to-top scans, pitch rises from the left of the image to the right.
  **Radar** sweeps a ray around the centre of the image, clockwise from 12 o'clock, once per pass. Pitch rises with the
  distance from the centre: the centre is OFFS, the corners OFFS + RANGE (so the full range is only reached on the
  diagonals), and TOP LINE plays the crossing furthest out. A ring around the centre holds one note all the way round.
- **SCAN LEN:** how long one pass across the image takes. Free running it goes from 0.25 s to 128 s (default 8 s). With
  a clock at CLOCK it counts beats instead: 1/4 beat to 128 beats, in powers of two (default 8 beats).
- **SENS** (default 50%): how faint an edge can be and still become a line. Turn it up to pick up soft edges, such as
  hills in haze; turn it down to keep only the strongest outlines. Rekja retraces the image when the knob comes to rest.
- **MERGE** (0 to 5% of the image height, default 1.5%): crossings closer together than this become one voice, at their
  midpoint. A drawn stroke has an edge on each side, so this stops every pen line sounding twice.

Edges that lie almost along the scan line (within 15 degrees of it) never sound: the scan would cross their whole length
at once. In a left-to-right scan, those are the near-vertical edges; in Radar, the stretches of a line that point
  towards the centre.

### Rhythm

- **GRID** (Off, or 2, 3, 4, 6, 8, 12, 16, 24, 32, 48 or 64 steps per scan; default Off): divides each pass into equal
  steps. Rekja reads the image only at the start of each step, so voices start, stop and change pitch on the step
  boundaries and hold in between: the scan becomes a step sequencer. With a clock at CLOCK the steps fall on the beat,
  and the tooltip also shows a step's note value (an 8-beat scan with 32 steps is "32 (1/16)"; 3, 6, 12, 24 and 48 give
  triplets, such as "12 (1/4T)"). The screen draws a faint line at each step boundary. The scan line, POS and EOC keep
  moving smoothly.
- **RETRIG** (default Off): when a voice that is already sounding strikes again.
  - **Off:** a line that stays under the scan keeps one long gate, and its pitch slides or steps under it (legato).
  - **Note:** the voice strikes again whenever its pitch reaches a new note: a new scale note with QUANT on, or a new
    semitone with QUANT off (the pitch still glides between them). Works with GRID off too, so a sloping line plays
    separately struck notes instead of one held gate.
  - **Step:** every sounding voice strikes again on every GRID step. Needs GRID; with GRID off it acts like Off.

  A strike drops the gate for 1 ms and raises it again with a TRIG pulse, just like a new note, so envelopes driven by
  either GATE or TRIG retrigger. The TOP LINE jacks follow the same rules.

### Chords

- **CHORD** (Off, Triad, 7th, 9th, 11th, 13th; default Off): the POLY jacks play a chord built on the top line instead of
  one voice per crossing. Its root is the TOP LINE note snapped to the scale (always, even with QUANT off, since the
  chord is built from the scale), and its notes stack every other scale note above the root: in C major a triad on D is
  D F A, a 7th on G is G B D F, and a 13th on C is C E G B D F A. The POLY jacks carry one channel per chord note (3 to
  7), and the **Poly voices** setting doesn't apply. The TOP LINE jacks still play the melody, so one image gives a tune
  and its harmony. Set the chord's register with **Chord octave** in the context menu (default one octave below the top
  line).
- **STRUM** (-300 to +300 ms, default 0): the time between one chord note starting and the next. Positive strums up
  from the lowest note, negative down from the highest, 0 plays them together. The notes all stop together.

The chord sounds while the top line has a crossing, and RETRIG works on the whole chord: **Off** holds it while the root
moves underneath, **Note** strikes it again when the root reaches a new scale note, **Step** on every GRID step. Each
strike is strummed again. The screen shows the chord's notes at the top left (bright while it sounds) and hides the
voice dots.

### Transport

- **CLOCK:** a clock here sets the tempo; SCAN LEN then counts beats and the scan locks to the pulses, so it always
  starts on a beat. Set the pulses per quarter note in the context menu (**Clock PPQN**, default 1). The screen shows the
  tempo it measured.
- **RESET:** button and trigger input: back to the start of the scan. With a clock patched, the next pulse is beat 1.
- **PLAY:** button and trigger input. The button latches (lit while playing); a trigger at the jack toggles it. When
  stopped, the scan holds where it is and every gate is low.
- **PHASE:** 0 to 10 V sets the scan position directly, overriding SCAN LEN and CLOCK: 0 V is the start, 10 V the end.
  Patch a slow LFO here to sweep back and forth. PLAY still has to be on for voices to sound.

### Outputs

| Jack | |
|---|---|
| **POLY V/OCT** | One channel per voice; how many is set in the context menu (**Poly voices**, 1 to 16, default 8). A voice's pitch holds after its gate drops. With CHORD on: one channel per chord note. |
| **POLY GATE** | 10 V while that voice's line is under the scan. |
| **POLY TRIG** | A 1 ms pulse when the voice starts on a new line. |
| **TOP LINE V/OCT** | Pitch of the highest crossing (held when there's nothing under the scan). |
| **TOP LINE GATE** | High while there's any crossing at all. |
| **TOP LINE TRIG** | A 1 ms pulse when the top line changes to a different edge. |
| **EOC** | A 1 ms pulse at the end of each pass (with PHASE: when it wraps from 10 V back to 0 V). |
| **POS** | Scan position, 0 to 10 V. |

**How voices get their channels.** A voice keeps its channel for as long as its line stays under the scan, so its
gate stays high and its pitch moves smoothly. When a new line arrives, it takes the next free channel, starting from the
top of the image. Channels are handed out in rotation, so one that has just been freed isn't reused straight away,
which gives its envelope time to release. If every channel is busy, a new line waits until one is free. A closed shape, such as a circle, is crossed
twice, and each crossing is a voice of its own.

## The screen

![The screen while the scan passes through the sun](images/rekja/screen.png)

1. **The image**, dimmed so the lines show up over it. It shows "click to load an image", "loading..." or "could not
   load that image" when there's no picture.
2. **Lines**: the outlines Rekja found. Only these can sound. SENS changes how many there are.
3. **Top line**: the white ring marks the highest crossing, the one the TOP LINE jacks play.
4. **Voices**: a dot for each voice that's sounding, one colour per channel. Here the scan crosses the sun (twice: top
   and bottom) and four ridges.
5. **File name** of the image.
6. **Scan line**: where the scan is now (in Radar, a ray from the centre).
7. **Clock tempo**: shown while a clock is running at CLOCK.

With GRID on, faint lines across the screen mark the step boundaries (spokes in Radar).

## Context menu

- **Load image...** and **Clear image**.
- **Poly voices**: 1 to 16 channels at the POLY jacks.
- **Scale (QUANT on)**: Chromatic, Major, Natural minor, Harmonic minor, Melodic minor, Dorian, Phrygian, Lydian,
  Mixolydian, Locrian, Major pentatonic, Minor pentatonic, Blues, Whole tone, Hirajoshi or Japanese (in).
- **Root**: the scale's key note, C to B.
- **Clock PPQN**: 1, 2, 4, 8 or 24 pulses per quarter note.
- **Chord octave (CHORD on)**: -3 to +3 octaves from the top line note (default -1).
- **Show image** and **Show edge lines**: what the screen draws. They don't change the sound.

The image's file path, the voice count, scale, root, PPQN, chord octave and the two display settings are saved with the patch. The
image itself is not: if you move or delete the file, Rekja shows "could not load that image" when the patch opens.

## Tips

- **Pick images with clear outlines.** Landscapes, skylines, silhouettes, line drawings and high-contrast photos work
  well. A busy photo can give dozens of short lines; turn SENS down, or lower **Poly voices**, to thin them out.
- **Draw your own.** A few strokes in any paint program make a score: the higher the stroke, the higher the note. Raise
  MERGE if each stroke plays twice.
- **Glide or step.** With QUANT off, slopes in the image become portamento. With it on, they become runs of scale notes;
  set RETRIG to Note to strike each one.
- **Sequence a picture.** Patch a clock, set GRID to 16 and RETRIG to Step: every line plays a steady pulse whose pitch
  follows the line's shape.
- **The skyline is a melody.** TOP LINE follows the upper edge of the picture, so it gives one clear line even when the
  POLY jacks are playing a dense chord.
- **Turn the image.** The five DIR settings read the same picture as five different pieces.
- **Radar likes round things.** Suns, flowers, targets, spirals and faces drawn around the middle of the picture: rings
  hold notes, spokes are silent, and a spiral plays a long rising or falling glide.
- **Scan with PHASE.** A triangle LFO into PHASE sweeps forwards and backwards, and a stepped voltage jumps between
  parts of the image.
- **Images are reduced on load.** Rekja works on a copy no larger than 640 pixels on its longer side, so very large
  pictures load quickly and don't gain detail.
