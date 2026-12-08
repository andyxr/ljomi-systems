# Vol

Six synced stems, one gate input, and effects that always land on something you can hear.

![Vol in a patch: an LFO fires gates into CV IN; reverse is engaging on lane 3](images/vol/in-use.png)

Vol plays up to six stems from one song in lock-step, like [Tracker](Tracker.md). Instead of a gate per effect, it has
one gate input, **CV IN**. Each time a gate arrives, Vol picks a random lane and plays that lane's chosen effect
(**reverse**, **loop roll**, **tape stop** or **stutter**) for as long as the gate stays high. It only picks lanes
where the effect would actually be **audible**. Vol looks ahead in each file, so a gate never lands on a stretch of
silence. When the gate drops, the lane returns **Flux-style** to exactly where it would have been, so nothing ever
drifts out of time.

Patch a sequencer, a clock divider, a random gate source or a drum trigger into CV IN, and Vol turns it into
effects that are always heard.

## Quick start

1. Add **Vol** (under **Ljomi Systems** in the module browser) to your patch.
2. Click a lane's screen and pick a WAV, or right-click the module and choose **Load folder of stems** to fill all
   six lanes at once.
3. Patch the lane outputs into a mixer.
4. Pick an effect for each lane with its **REV / ROLL / STOP / STUT** button. A lane with no effect never receives
   gates.
5. Set the tempo: right-click > **Tempo (stems' BPM)**, or patch a clock into **CLOCK**.
6. Press **PLAY**, then send gates to **CV IN**.

## Panel

![Vol panel](images/vol/panel.png)

### Lanes

Each of the six rows is one stem: a screen, four effect buttons and a stereo output.

- **Screen:** click it to load a WAV into that lane (see [Lane screens](#lane-screens) below).
- **REV / ROLL / STOP / STUT:** choose the lane's effect. A lane has one effect at a time: lighting one turns the
  others off, and pressing the lit one again leaves the lane with none.
- **L / R:** the lane's stereo output. If only L is patched, it carries the mono sum (L+R)/2.

### Effects

Every effect plays for as long as the gate is high.

| Effect | While the gate is high | Knob |
|---|---|---|
| **REV** (reverse) | Plays backwards from the moment the gate arrived. | none |
| **ROLL** (loop roll) | Repeats the beat-grid slice the gate arrived in. It starts from where the gate arrived, so there's no jump in. | **LEN** (under ROLL): the slice length |
| **STOP** (tape stop) | Slows to a halt, like a turntable powering down, then stays silent. | **TIME** (under STOP): how long it takes to stop |
| **STUT** (stutter) | Chops the stem on the beat grid: sound for the first half of every step, silence for the second. | **LEN** (under STUT): the step length |

The three knobs step through 1/64, 1/32, 1/16, 1/8, 1/4 (default), 1/2, 1 bar and 2 bars, and apply to all lanes.

When the gate drops, the lane crossfades back (8 ms) to where the song is *now*, not to where the effect started.

### CV IN and THRSH

- **CV IN:** gate input (high above about 1 V). On each rising edge Vol picks a lane; on the falling edge that lane
  is released. One effect plays at a time: a new gate only arrives after the previous one has dropped.
- **THRSH** (-60 to 0 dB, default -30 dB) sets how loud a lane must be to count as audible. Vol checks the audio
  the effect is *about* to play:

  | Effect | Audio checked |
  |---|---|
  | REV | the 250 ms before the gate (reverse plays backwards through it) |
  | ROLL | the grid slice it will repeat |
  | STOP | the first half of TIME after the gate (the tape slows down and only gets halfway) |
  | STUT | the next LEN |

  A lane is audible when the loudest 10 ms of that stretch is above THRSH. Out of the audible lanes, Vol picks one at
  random. If none are audible, the gate is ignored.

Turn THRSH down to let quieter passages take effects; turn it up so only the loud parts do.

### Tempo and transport

- **CLOCK:** a clock here sets the effect grid. Choose its pulses per quarter note in the context menu (**Clock
  PPQN**). Without a running clock, the tempo from the context menu sets the grid. The stems always play at their own
  speed; the tempo only decides how long a beat is for ROLL, STOP and STUT.
- **PLAY:** button and trigger input. The button latches (lit while playing); a trigger at the jack toggles play /
  stop. At the end of the longest stem, play stops unless **Loop** is on; pressing PLAY again starts from the top.
- **RESET:** button and trigger input: back to the start. Like any jump, it cancels the effect that's playing.

## Lane screens

![One lane screen while reverse plays](images/vol/lane-screen.png)

1. **Stem name**: long names scroll. Shows "click to load", "loading..." or "load failed" when there's no stem.
2. **THRSH mark**: the white line on the level meter. The meter must reach it for a gate to land here.
3. **Selected effect**: dim while waiting, bright while it plays. The whole screen flashes in the effect's colour
   when a gate lands on this lane.
4. **Level meter**: the loudness at the point the lane is playing. It lights in the effect's colour when a gate
   arriving *right now* could land on this lane, and stays grey when it couldn't (quiet passage, or no effect
   selected).
5. **Timeline**: how far through the stem the song is, with a green playhead.
6. **Read position** (while an effect plays): where the sound is actually coming from, in the effect's colour. Here
   reverse is playing, so it moves backwards.
7. **Return point** (while an effect plays): the white tick shows where the song is, which is where the lane
   rejoins when the gate drops.

## Chaining units (up to 18 lanes)

Place a second Vol so it **touches the right side** of the first, and it becomes lanes **7-12**. A third touching the
second becomes lanes **13-18**. There's nothing to patch: the units link as soon as they touch, and every stem in the
chain plays from one clock.

- **The first unit leads.** Its PLAY, RESET and CLOCK (and the Loop, Tempo and PPQN settings in its context menu) run
  the whole chain. On linked units these controls are shaded and do nothing; a linked unit's PLAY button shows
  whether the chain is playing.
- **CV IN stays independent.** Each unit's CV IN, THRSH, effect buttons and LEN / TIME knobs work on its own six lanes
  only. Patch a different gate source into each unit to have two (or three) sets of CV hitting one bank of stems.
- **Title and numbering.** A linked unit's title reads **VOL +**, and its lane screens, tooltips and context menu count on
  from the unit to its left.
- **Longest stem wins.** Playback stops (or, with Loop on, restarts) at the end of the longest stem in the whole chain.

Pull a unit away and it becomes a stand-alone Vol again, with lanes 1-6 and its own transport. It stops playing, so it
doesn't drift out of time with the rest. A chain holds at most three units: a fourth in the same row starts a new chain.

## Context menu

- **Loop**: wrap to the start at the end of the longest stem (otherwise play stops there).
- **Tempo (stems' BPM)**: type a value and press Enter, or pick a preset. A running clock at CLOCK overrides it.
- **Clock PPQN**: 1, 2, 4, 8 or 24 pulses per quarter note.
- **Load folder of stems...**: loads the first 6 WAVs in a folder, alphabetically.
- **Clear all stems**, and per lane: **Load WAV...** / **Clear**.

Stem paths, Loop, tempo and PPQN are saved with the patch.

## Tips

- **Give every lane an effect.** A lane with no effect selected never receives gates. To keep a stem dry, leave its
  buttons off; Vol will just pass it by.
- **Watch the meters.** The lanes lit in colour are the ones the next gate can land on. If none are lit, gates are
  being ignored: lower THRSH or choose effects for more lanes.
- **Gate length is the effect length.** Short gates give quick flicks of an effect; long gates let a roll or stutter
  run, or a tape stop come to a halt and sit in silence.
- **WAV files only.** 24-bit and float files are reduced to 16-bit on load to save memory.
