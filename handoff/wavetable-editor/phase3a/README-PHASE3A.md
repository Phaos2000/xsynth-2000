# Wave Programmer phase 3a: PATCH -> TABLE bake, final-output capture (drop-in package)

Cloud-built and tested only. Installs after phase 2 (replaces its WaveProgrammer.h and WaveResynth.h).
No engine change: the bake runs a private Engine instance on the worker; the live engine and patch are untouched.

## Files
- port/WaveBake.h (new): `table::bakePatch(State, Document, BakeOptions, ResynthControl)`.
  Applies every parameter except performance gestures (bend, mod wheel, pressure, sustain, sostenuto, all-notes/sounds off),
  50 ms preroll, plays the note, renders the timeline, captures the final output (L+R)/2, then builds frames with the
  recording path (pitch followed, phase aligned, DC removed by default). Reports the played vs detected note, capture
  window, output peak, and frames that do not repeat cleanly (detuned voices, noise, effects). Silent patches are refused.
- port/WaveResynth.h: BakeOptions phase pass-through (same file as phase 2 plus nothing else).
- port/WaveProgrammer.h: BAKE tab live. Tools row: NOTE (C1-C6, default C3), TIME (0.25-8 s, default 2 s), FRAMES,
  DC: REMOVE, LEVEL, PHASE. Command rows: CAPTURE: OUTPUT, COMPARE, KEYFRAMES (shown disabled until they exist);
  BAKE, CANCEL, STORE IN USER n. Report and stacked frame view in the canvas, strip previews the result.
- tests/BakeTests.cpp (7 checks: init patch bakes 16 x 2048 at C3, C4 bakes an octave up, note range, cancel, under 10 s),
  tests/WavetableUiTests.cpp (adds BAKE -> STORE through the UI: patch and assets unchanged until STORE, 16 x 2048 stored).

## Measured (cloud)
Init patch, 1.5 s timeline, 16 frames: 0.12 s. Detected C3 130.8 Hz, stable; every frame repeats cleanly.

## CMake (PC, later)
xsynth_bake_tests from tests/BakeTests.cpp + the same sources/libraries as the engine tests; add to $gateTargets.

## Next in phase 3
OSC / FILTER / AMP capture points (small offline-only taps in ExpandedEngine.h, after the audit batch),
freeze mode, A/B compare with spectral difference, keyframes (A -> B, presets, sounds), bakeability labels per keyframe.
