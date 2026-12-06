# Phase 3c: A -> B keyframes on the BAKE tab

Replaces the phase 3b copies of WaveBake.h and WaveProgrammer.h; adds WaveKeyframes.h.

## What it does
- MODE: TIMELINE (the 3a bake), A>B WAVE, A>B PARAM. SET A / SET B snapshot the current panel. TIME is off in A>B.
- A>B WAVE (default for A>B, design §14 item 1/2): renders A and B, takes one cycle of each just after its
  amp-envelope peak (never at sustain; 4 cycles averaged), aligns B to A over all harmonics, and fills the frames with
  the waveform morph (power-domain magnitude, shortest-path phase). Switches may differ between A and B.
- A>B PARAM (variations of one patch): one render per frame with continuous controls interpolated A -> B and each frame
  aligned to the previous; switches that differ (wave, modes, types) stay at A and are reported; performance controls
  stay neutral. Interpolation is linear in the stored control values for now; the per-parameter domains of §14 item 3
  (log cutoff, resonance clamp, PW domain, neutral ends) are the next refinement.
- At least 5 frames; a note below 9 frames.
- WaveBake.h: `renderPatch(...)` factored out of bakePatch (same behaviour).

## Tests (cloud)
- KeyframeTests.cpp (7 checks): WAVE ends differ (corr 0.59), midpoint level dip 0.000 dB, neighbouring frames corr >= 0.96;
  PARAM reports the held wave switch; fewer than 5 frames refused. 1.4 s for all.
- WavetableUiTests.cpp: adds A>B WAVE through the UI (mode, SET A, change wave, SET B, BAKE, STORE -> 16 x 2048).
- BakeTests (7) still pass. Windows UI test passes under wine.
