# DIGILORD — Developer Notes & Gotchas

Hard-won lessons from debugging. Read this before touching the editor rendering
or the build/test loop.

## ⚠️ #1 rule: the editor paints in DESIGN space, but `repaint()` takes PIXELS

`PluginEditor::paint()` begins with:

```cpp
g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kDesignW));
```

So **everything is drawn in design coordinates** (`kDesignW` × `kDesignH`, i.e.
1600 × 1236) and scaled down to the window. All the layout rects (`rGrid`,
`rRollGrid`, `rRoll`, `rDrums`, `rTranspose`, …) are stored in **design space**.

But `juce::Component::repaint()` expects **local pixel coordinates**. Calling
`repaint(rGrid)` with a design-space rect marks the *wrong* region dirty
(offset and larger than the real on-screen widget). Only the sliver where the
wrong region overlaps the real widget actually redraws.

**Symptom:** cursors/playheads that only paint part of a grid (drum cursor
missing its top rows, piano-roll cursor missing its middle), notes that don't
appear when clicked, buttons that light only halfway, stale "bleed" from a
previous view. It is intermittent-looking and survives OpenGL on/off.

**Always repaint a design-space rect through the helper:**

```cpp
repaintDesign (rGrid);         // NOT repaint (rGrid)
repaintDesign ({0,0,kDesignW,120});
```

`repaintDesign()` (in PluginEditor.cpp) scales the design rect by
`getWidth()/kDesignW` and adds a 1px AA margin before calling `repaint()`.

Mouse handling already converts the other way:
`p = e.position * (kDesignW / getWidth())` maps a pixel click back to design
space — keep using that for hit-testing.

## Diagnosing render bugs: harness vs live

- The offline render harness (`tools/render_main.cpp` → `dl_render`) uses
  `createComponentSnapshot`, which does **one full, unclipped paint**. It will
  look CORRECT even when the live plugin is broken, because the live plugin
  relies on **incremental clipped `repaint(region)`** calls.
- So: **if the harness looks fine but the live plugin is broken, suspect the
  repaint regions** (see rule #1), not the drawing code.
- OpenGL is a red herring for this class of bug — the wrong-region repaint
  breaks the software renderer too; it's just masked by any full repaint.

## Build & test loop

Cloud (headless Linux) — compile-check + offline screenshots:
```
cmake --build build --target dl_render -j4
DL_DRUM=8 build/dl_render_artefacts/Release/dl_render   # writes /tmp/dl_editor.png (1200x927 = 0.75 * design)
```
Useful env hooks in render_main: `DL_DRUM=8` (SMP page), `DL_ROLLRUN` (arm
sequencer so playheads draw), `DL_SONG` + `DL_VOICE` + `DL_SONGRUN` (song view),
`DL_SMPGRID`, `DL_TAPESTOP`, `DL_SMPAUDITION`, `DL_GENTEST`, `DL_TRANSTEST`.
Crops: multiply design coords by 0.75 for the PNG.

Mac (Patrick's machine) — real plugin build + install:
```
cd /Users/patrick/digilord; git fetch origin; git checkout vst-phase1-panels; git pull
cmake -B build -S .; cmake --build build --target DIGILORD_All -j8
```
Builds+installs **AU, VST3, Standalone** (FORMATS in CMakeLists; **no VST2**).

### Stale-plugin trap
- Ableton caches the loaded binary. After a rebuild, **quit Ableton and Rescan**
  (Preferences → Plug-Ins) or it keeps running the old one.
- Load the **VST3/AU**, never a leftover `DIGILORD.vst` (VST2) in
  `~/Library/Audio/Plug-Ins/VST/` — delete it. Most "my change did nothing"
  reports were a stale VST2 / un-rescanned host.
- The DRUMS header shows the build string (`DL_BUILD` in PluginEditor.cpp).
  **Confirm the version on screen matches what you just built** before debugging.

## OpenGL

`DL_USE_OPENGL` (CMakeLists) gates an `OpenGLContext` on the editor for Retina
performance. It is currently **0 (off)**. It was wrongly blamed for the repaint
bug above; with repaints fixed it can be re-enabled, but if it ever introduces
real artifacts, continuous repainting + correct dirty regions are prerequisites.

## Coordinate quick-reference

- Design space: `kDesignW` × `kDesignH` (1600 × 1236).
- Window/pixel scale: `s = getWidth() / kDesignW` (0.75 at default size).
- Design → pixel: multiply by `s`.  Pixel → design: multiply by `1/s`.
- Layout rects, `cellRect`, `slot()`, `placeCtl` etc. are all design-space.

## Grid interaction model (notes & triggers)

Note/trigger entry worked all along — it was **invisible** until the repaint
fix (rule #1), because placing a note called `repaint(rRollGrid)` with a design
rect and the update never reached the right pixels. If editing ever "stops
working" again, check the repaint first, not the mouse logic.

### Piano roll (melodic voices) — `mouseDown`/`mouseDrag`, PluginEditor.cpp
- Note area is `rollNotesRect()` = `rRollGrid.withTrimmedLeft(26)` (26px = the
  keyboard strip). Clicking the keyboard strip instead drags the pitch view
  (`draggingRollPitch`, scrolls `rollViewBase[voice]`).
- `sw = width/kSteps`, `lh = height/kRollLanes`. From a click:
  `step = (x-rn.x)/sw`, `lane = (y-rn.y)/lh`,
  `idx = rollPageOffset() + step` (page 1 = 0, page 2 = 32),
  `pitch = rollViewBase[voice] + (kRollLanes-1 - lane)`.
- Storage: per-voice `proc.voiceSeq[voice][idx]` (MIDI note, -1 = empty) and
  `proc.voiceLen[voice][idx]` (length in steps). Voices 0..4 =
  chords/bass/melody/melody2/sample.
- Click an empty cell → place a 1-step note at `pitch`; then **drag right to
  lengthen** (`paintingRoll` + `rollDragOnset`). Click anywhere along an
  existing note → delete it (scan back for the onset whose `len` covers `idx`).
- The length **handle** (`rollHandleRect`) drag sets the viewed voice's STEPS
  (`<voice>_steps`, 1..64, integer; LENGTH knob). Page auto-follows the playhead.

### Drum grid — `mouseDown`, PluginEditor.cpp
- Cells via `cellRect(lane,step)`; `step = (x-rGrid.x)/width*kSteps`,
  `lane = (y-rGrid.y)/height*kDrumLanes`. 8 drum rows (`kDrumRows`); the 9th
  lane (`kDrumLanes=9`) is the SMP selector, no cells.
- Click toggles `proc.rowData(lane)[step]`; drag paints (`paintingGrid`,
  `paintValue`). The step-length handle (`gridHandleRect`) sets `uiDrumPatLen`.

### SMP slice grid (brush model) — see v9.9
- The 16 pads select the active slice (`uiSmpSelSlice`) and audition it.
- In GRID mode, clicking a column places the **selected** slice in that column
  (the clicked row is ignored); drag paints it across steps. Stored in
  `proc.smpCell[slice][step]`; playback plays slice = lit row.
