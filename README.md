# DIGILORD

A groovebox synthesizer plugin (VST3 / AU), MC-505-inspired UI. Built with JUCE.

This is an early scaffold: an internal 16-step sequencer drives a mono synth
voice (saw + sub → ladder filter → ADSR) plus kick/snare/hat drums. More voices,
the full MC-505 panel, the sequencer editor, FX and the A/B pattern-morph
crossfader are being added in passes.

## Getting the built plugin (no tools needed)

GitHub Actions builds the plugin in the cloud. To grab it:

1. Go to the **Actions** tab of this repo.
2. Open the latest **build** run (green check).
3. Scroll to **Artifacts** and download **DIGILORD-macOS** (a `.zip`).
4. Open the downloaded ZIP. Unzip `DIGILORD.vst3.zip` for Ableton Live,
   `DIGILORD.component.zip` for Audio Units, or `DIGILORD.app.zip` for the
   standalone app. Each bundle contains Apple silicon and Intel builds.

### Install (macOS)

Copy the plugin to your user plugin folder:

- VST3 → `~/Library/Audio/Plug-Ins/VST3/`
- AU   → `~/Library/Audio/Plug-Ins/Components/`

Because the build isn't code-signed, macOS quarantines it. Clear that once:

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/DIGILORD.vst3
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/DIGILORD.component
```

Then rescan plugins in your DAW. The **standalone app** needs no install —
double-click it to try the synth without a DAW (also clear quarantine on it).

## Building locally (optional)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

JUCE is fetched automatically by CMake.
