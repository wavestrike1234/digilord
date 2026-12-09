# DIGILORD — Max → VST parity reference

Authoritative notes on how the original Max for Live device (`DIGILORD_v363`) behaves,
extracted from the uploaded `.amxd` patch (embedded gen~ + JavaScript), so the VST port
can match it without re-reverse-engineering the patch every session.

Source of truth, in order: this file → the `.amxd` patch JSON/JS → git history.
When porting a new section, add its Max behavior here.

---

## Building / installing (IMPORTANT)

`DIGILORD` is only the shared-code static library — building it does NOT produce a
plugin bundle. To build and install the actual plugin, build **`DIGILORD_All`**:

```bash
cd ~/digilord && git pull && cd build && cmake --build . --target DIGILORD_All -j8
```

`COPY_PLUGIN_AFTER_BUILD TRUE` then installs to `~/Library/Audio/Plug-Ins/VST3/`
(and `.../Components/` for AU) on macOS automatically. Format targets:
`DIGILORD_VST3`, `DIGILORD_AU`, `DIGILORD_Standalone`, or `DIGILORD_All` for all three.
The header shows a `DL_BUILD` version stamp — confirm it matches after loading.
(Headless Linux skips Standalone/AU: `juce_audio_utils` is linked only on APPLE/WIN32,
so here build `DIGILORD_VST3` only.)

---

## Piano roll (melodic sequencer)

Max JS model (`RPARTS=['synth','bass','melody','melody2']`; 'synth' = the CHORDS voice):

- `ROLL[voice]` — a note list: each note is `[step, pitch, len, acc]`.
- `PSTEP[voice]` — the voice's length in steps (`plen()` → default 32).
- `RONLY[voice]` — 0 = play the generated pattern (`ghost`), 1 = play the hand-edited `ROLL`.
- `ghost(voice)` — derives notes from the step pattern `PAT[voice]`:
  - bass: `[step, 36+KEY+pitch, slide?min(len+1,9):1, acc]`
  - melody/melody2: `[step, melat()/melatP(), min(len,4), acc]`
  - synth (chords): expands `chordat(step)` into up to 4 chord tones, each `[step, note, min(len,8), acc]`
- `rollclear()` → `ROLL[view]=[]; RONLY[view]=1` (empty + manual mode).
- `rollclip()`  → copy current view (its notes, or the ghost) to `DLCLIP`.
- `rollpaste()` → paste `DLCLIP` into the view, dropping notes past `plen`.
- `chordat()` builds a diatonic chord from the master KEY/scale rooted on the step's pitch.

### VST port (this repo)

Simplified but behavior-matched. One note per step per voice, plus a per-step length:
- `voiceSeq[5][kRollSteps]` — root MIDI note per step (or -1 = rest). Voices: 0 chords, 1 bass, 2 melody, 3 melody2, 4 sample.
- `voiceLen[5][kRollSteps]` — note length in steps (>=1); a note sustains this many steps before note-off (`seqHoldV`).
- CHORDS voice (0): the single root is baked into a diatonic triad+octave by `chordTones(root)` (master key/scale), matching Max `ghost`/`chordat`. Plays polyphonically (`seqChord0`), shows chord tones faintly behind the root in the roll draw.
- CLEAR/COPY/PASTE buttons (`roll_clear`/`roll_copy`/`roll_paste`) → `clearRollVoice`/`copyRollVoice`/`pasteRollVoice` (clipboard = `rollClipSeq/Len`).
- Editing: click a cell to place a 1-step note (click same note again to remove); drag right to lengthen (covered steps are cleared so they don't retrigger).
- Voice selector buttons only change the VIEW; every voice plays its own line at its own length simultaneously.

Not yet ported: the explicit `RONLY` generated-vs-manual toggle (the port treats `voiceSeq` as the single source), and chords spanning more than the one-octave roll window.

---

## Tape section (master gen~)

Drag-based, no STOP/PLAY buttons in Max. Controls: `thold` (dragging the cassette),
`tspd` (dragged speed 1→0), `trew` (reverse), `tstut` (stutter 0–5).
Physics: `tlag` (samples behind live), `trate` (speed, ~60 ms inertia), snap-back crossfade on release.
Ported in `MasterFx.h` (`TapeVari`); reels in `TapeDisplay.h` follow `tapeSpeed()`.
The VST's STOP (latch) / PLAY (lit when live) buttons are extras on top of the Max drag model.
SYNC button: no equivalent in Max — currently a placeholder (unwired).

## Synth engines

- TB-303 (`Tb303Voice.h`): ported from Max "Monkey Drummer 303" gen~ (BLEP osc, zero-delay ladder, accent sweep, sub, MOD cutoff mode).
- SH-101 (`Sh101Voice.h`): ported SH-101 gen~ (BLEP saw + PWM pulse + sub + noise, 24 dB ZDF ladder, timing-cap ADSR, key tracking).

## SMP / BREAK slicer page (to build)

Selected via the SMP lane button (no row on the main 8-drum grid). Workflow:
- Load a sample (drag, or click to browse) -> waveform shows, divided into DIV slices (`bkseg`, 1-16; the vertical lines).
- `break_loop_mode` LOOP/SEQ: LOOP = the whole sample just loops; SEQ = the SMP grid plays.
- `break_grid_mode` GRID/EDIT: EDIT = view the waveform (see slices); GRID = view the SMP's own step grid.
- The 16 numbered pads AUDITION slices only: click pad N -> hear slice N (the Nth 1/DIV segment).
- The SMP has its OWN step grid (separate from the 8 drums). Placement: auditioning a slice selects it;
  clicking a step on the SMP grid drops the SELECTED slice there; clicking a filled step clears it.
- Plays polyphonically alongside the drums. Controls PITCH, RANDOM(scramble), BOUNCE, GATE, RATE/LEN, TIME,
  REVERSE, RND PITCH act on slice playback. `drumGrid[8]` is the break lane data (currently triggers the sampler).
Max params: bkseg(1-16 slices), bkspeed, bklvl, BKSCRAM(scramble), plus the break_* params already in DigilordParams.h.

## Key / scale lock + generation database

- SCALES (Max, variable length): 0 minor-pentatonic {0,3,5,7,10}, 1 phrygian, 2 dorian,
  3 aeolian {0,2,3,5,7,8,10}, 4 major {0,2,4,5,7,9,11}. In `kDlScales` (PluginProcessor.cpp).
- `lockToScale()` = Max `lk()`: snaps a note to the nearest scale tone rooted at master_key,
  when master_lock is on (default on). Applied to chords, bass, melody, melody2 and live play
  (NOT the sampler voice). chordTones + generateNotes use these scales.
- Beat database (BeatDB.h): 26 base + 8 acid patterns (Max BEATDB + ATPL), 7 rows
  (kick,rim,snare,clap,chat,ohat,cowbell) x 32. `genBeatDrums()` = Max genbeat(): per-voice
  weighted row pick (hits x acid-weight), random +-1 shift on non kick/snare, occasional ghost
  drop; rim/clap/cowbell probabilistic. ACID weight: acid patterns 4 when ACID on, else 0.001.
- HPF (chords, Juno output): Max 4-mode hpf 0 bass-boost shelf / 1 flat / 2 225Hz / 3 680Hz
  (two cascaded 1-pole HPs). chords_hpf param is 0-3.

## FX

- Gate (`MasterFx.h`): `gsubT` per-pattern subdivisions, bar-phase gating.
- Delay: tempo-synced tape delay (beat selector, age-driven wow/flutter/dropouts/hiss, ping-pong).
- Reverb: SPRING (dispersive allpass) / PLATE; wet-only (send architecture).
- Mixer sends: reverb/delay are per-channel sends feeding send buses, not master inserts.
- Sidechain: active only when the kick (or chosen source) is actually audible.
