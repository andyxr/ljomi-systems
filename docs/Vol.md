# Vol

Six stems play in sync, like Tracker. A gate at **CV IN** always lands on an *audible* stem: it goes to a random
lane whose selected effect would actually be heard, and that lane plays the effect while the gate is high. When the
gate drops, the lane returns Flux-style to where it would have been anyway. If no lane would be heard, the gate is
ignored.

## Controls

- **Lane screens**: stem name, selected effect, a level meter with the threshold mark (white line), and a thin
  position bar. The meter lights in the effect's colour while a gate right now would land on that lane. The screen
  flashes when a gate does land. Click a screen to load a WAV.
- **REV / ROLL / STOP / STUT** buttons (per lane): pick the lane's effect. One per lane: lighting one turns the
  others off; press the lit one again for none. A lane with no effect never receives gates.
- **CV IN**: gate. Rising edge: choose a lane; falling edge: release.
- **THRSH** (-60 to 0 dB): how loud the audio the effect is about to play must be. Vol looks ahead in the file:
  - ROLL: the grid slice it will repeat
  - REV: the 250 ms before the engage point (reverse plays backwards from there)
  - STOP: the first half of TIME after the engage point (the tape winds down over TIME and gets halfway)
  - STUT: the next LEN

  "Loud enough" means the loudest 10 ms block in that stretch is above THRSH.
- **LEN** (roll), **TIME** (stop), **LEN** (stutter): effect lengths, 1/64 to 2 bars. Reverse runs for as long as
  the gate is held.
- **CLOCK**: sets the effect grid (PPQN in the context menu). Without a running clock the menu tempo sets it.
  The stems always play at their own speed.
- **PLAY**: latching play / stop; a trigger at its jack toggles it. **RESET**: back to the start (button or trigger).
- **L / R** per lane: if only L is patched it carries the mono sum.

## Context menu

- **Loop**: wrap to the start at the end of the longest stem (otherwise play stops there).
- **Tempo (stems' BPM)**: type a value or pick a preset. A running clock overrides it.
- **Clock PPQN**: 1, 2, 4, 8 or 24.
- **Load folder of stems**: the first 6 WAVs alphabetically. **Clear all stems**, and per-lane Load / Clear.
