# MERGE v2.0 — 3-Module Hybrid FX Processor (Time • Pitch • Pump)

**Bespoke Audio** | C++20 / JUCE 8.0.12 | Formats: VST3, AU (`aumf`), CLAP 1.2.10, Standalone

## Key v2.0 Industrial Upgrades
- **Constant 24.0 ms PDC Partitioning:** 20.0 ms M02 Pitch Engine + 4.0 ms ITU-R BS.1770-4/-5 4x Polyphase True-Peak Lookahead Limiter across 44.1 kHz–192 kHz.
- **M01 Time & Gate (Cyan):** 24-second circular ring buffer with 16-tap/32-tap Polyphase Kaiser-Windowed Sinc interpolation, speed-adaptive Cytomic ZDF anti-aliasing, cosine De-Click crossfader, and 4 trigger modes (`Host Sync`, `Transient`, `MIDI Trig`, `M02 Sustain Link`).
- **M02 Chord-Sway Pitch (Amber):** Mid-Linked WSOLA pitch shifter bounded strictly to 20.0 ms latency, decimated YIN Mono tracking, dual-envelope sustain detector, MIDI Follow, and 4 contours.
- **M03 Sidechain Pump (Magenta):** Zero-latency Dynamic Phase Dual-Cascaded ZDF Low-Shelf crossover (eliminates LR4 parallel-mix notches and transient overshoot) with mono/stereo `EXT SC IN`.
- **6-Permutation Click-Free Router & 60 Hz VBlank Scope:** 8 ms equal-power routing crossfade, lock-free SPSC telemetry queue, `VBlankAttachment` oscilloscope, interactive 1/16-snapped spline node editor, A/B compare, 32-step UI Undo/Redo, and `stateVersion 2/3` recall.

## Build & Validation
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j8
ctest --test-dir build -C Release --output-on-failure
pluginval --strictness-level 5 --validate build/MERGE_artefacts/Release/VST3/MERGE.vst3
```
