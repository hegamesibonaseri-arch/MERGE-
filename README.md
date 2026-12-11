# MERGE — 3-Module Hybrid FX Processor (VST3 • AU • CLAP • Standalone)

**MERGE** is a C++20 / JUCE 8 real-time multi-effect workstation combining:
- **Module 01 (`TIME & GATE`):** 24-second circular ring buffer (up to 4 bars at 40 BPM) with host-sync / transient / MIDI-note / sustain-link triggers and cosine anti-click crossfading.
- **Module 02 (`CHORD-SWAY PITCH`):** Sustain-triggered harmonic voice-leading pitch sway with MIDI chord following, decimated YIN pitch-period tracking (mono mode) and an anti-imaging SVF filter.
- **Module 03 (`SIDECHAIN PUMP`):** Sample-accurate rhythmic ducking with an optional 24 dB/oct Linkwitz-Riley "Sub-Safe" crossover (80/120/160 Hz), 0–5 ms gain smoothing (anti-click; this is smoothing, not look-ahead) and external sidechain (`EXT SC IN`) triggering.

## Latency & bypass

The plugin always reports a **constant 24 ms of latency** (`getLatencySamples()`), independent of the Poly/Mono setting. Host bypass (`Bypass` parameter / `processBlockBypassed`) outputs the input delayed by exactly that amount, so toggling bypass never shifts the track in time. With Master Mix at 0 % or all three modules bypassed (limiter off) the output is a bit-exact delayed copy of the input.

## State

Parameters **and** custom curve nodes are saved with the project (`stateVersion` 2). Older states without curve data still load. Undo/Redo and A/B are UI-level snapshots and never record host automation.

## Build & Validation

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j8

# headless DSP / state self-tests (also registered with CTest)
ctest --test-dir build -C Release --output-on-failure

# QA validation across sample rates and block sizes
pluginval --strictness-level 5 --validate-in-process build/MERGE_artefacts/Release/VST3/MERGE.vst3
```

CMake options: `MERGE_BUILD_CLAP` (default ON), `MERGE_COPY_PLUGIN_AFTER_BUILD` (default OFF, needs admin on Windows), `MERGE_BUILD_TESTS` (default ON).
