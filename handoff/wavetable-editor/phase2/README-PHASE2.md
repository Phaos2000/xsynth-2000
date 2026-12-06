# Wave Programmer phase 2: recording -> wavetable (drop-in package)

Built and tested in the cloud only. Lands on the PC after phase 1 builds there, under BUILD.lock.
Replaces the phase-1 copies of WaveAnalyze.h, WaveConvert.h and WaveProgrammer.h.

## Files
- port/WaveResynth.h (new): `table::resynthesize(mono, rate, ResynthOptions, ResynthControl)`.
  - Pitch: YIN on a decimated copy (5 ms hops, 27 Hz floor, 2 kHz ceiling), octave-error snapping against neighbours,
    half-frequency check, full-rate refinement on a two-period window, unvoiced gaps filled log-linearly. OCT -1 / +1.
  - Lock: one frequency (median or given), fine-tuned within +/-30 cents per hop.
  - Extraction: cycles follow the integrated pitch phase; 128-tap Kaiser sinc warp; the shift between neighbouring
    cycles corrects the local period (3 passes); harmonics kept up to what source and output can hold; no seam step.
  - Averaging of 1-8 cycles per frame (API; UI keeps 1 for now).
  - Phase: ALIGN (frame 0 sine phase, then sub-sample cross-correlation over all harmonics to the previous frame),
    KEEP (cycles start on the tracked phase), OFF (cycles start exactly at the frame position).
  - Frames without clear pitch are rebuilt by the waveform morph (power-domain magnitude, shortest-path phase).
  - Level: SOURCE (peak fitted only if it would clip) or FLATTEN (each frame to the loudest frame's peak).
  - Report: "D3 - 147.0 HZ - VARIES +/-34 CENTS", "GLIDES 100.4 -> 142.3 HZ", "STABLE", "LOCKED ...".
  - Cancel flag and progress, checked during tracking and per frame.
- port/WaveAnalyze.h: frame-drift veto (a grid whose frames walk against the material is a recording);
  non-power-of-two grids also offer "AS A RECORDING" (alternative 0). Shorter recording basis text.
- port/WaveConvert.h: clearer note when the clip guard lowers the level by under 0.1 dB.
- port/WaveProgrammer.h: IMPORT runs recordings through resynthesize; PITCH (FOLLOW, LOCK, OCT -1, OCT +1),
  PHASE (ALIGN, KEEP, OFF), FRAMES (8-256), LEVEL (SOURCE, FLATTEN) are live; PITCH line in the report;
  controls disable while the worker analyzes.
- tests/ResynthTests.cpp (new, portable, 44 checks), tests/WavetableUiTests.cpp (adds a recording import:
  FRAMES 16 -> 16 x 2048 published), tests/test_analyze.cpp (adds the sung-note case; cloud harness form).

## Measured (cloud, 48 kHz unless noted; error = waveform difference vs the ideal cycle)
| Source | Pitch | Worst frame error |
|---|---|---|
| Steady saw A2 | 110.0 Hz, STABLE | -124 dB |
| Saw with +/-50 cent vibrato at 5 Hz | track within 3.6 cents | -51 dB |
| Glide 98 -> 147 Hz | track within 2.2 cents | -40 dB |
| Weak fundamental (H1 -20 dB) 150 Hz | no octave error | under -60 dB |
| 30 Hz / 1500 Hz saw | within 5 cents | -73 / -134 dB |
| 44.1 / 96 kHz C4 | within 2 cents | under -55 dB |
| Noise gap in the middle | 5 of 15 frames rebuilt | others under -40 dB |
20 s recording: 1.2 s on the cloud machine (64 frames).

## CMake (PC, later)
add_executable(xsynth_resynth_tests tests/ResynthTests.cpp) with include dir port; add_test(NAME resynth ...);
add xsynth_resynth_tests to $gateTargets.

## Not yet (later in phase 2)
Region handles on an overview, averaging selector, adaptive frame count, tonal-only extraction,
multi-file keyframes (after phase 3's keyframe engine). Reference-tuner comparison on real recordings.
