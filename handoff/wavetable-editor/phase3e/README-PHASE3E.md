# Phase 3e: per-parameter curves for A>B PARAM, MORPH SWEEP folded in

## A>B PARAM blends each control where equal steps sound equal (§14 item 3)
- Cutoff (VCF A, VCF B): in octaves (geometric). If one end is 0 (OFF) it stays linear.
- Resonance (VCF A, VCF B): in log(1/damping), so the last bit of resonance near self-oscillation gets as many frames as the first.
- Pulse width (VCO1, VCO2): in log of the narrow side of the duty cycle; linear if the sweep crosses a square wave.
- Held at A (reported as "N controls differ and stay at A"): switches, LFO/EG1/EG2 pitch depths, and VCO2 tune when sync is off (a detuned VCO2 beats, which a single cycle can't hold).
- Everything else: linear, as before.

Measured (saw-like waves, cutoff sweep .04 -> .9, 9 frames, brightness = spectral centroid in octaves):
largest/smallest brightness step ratio 2.3-2.9 with octave blending vs 25-29 with linear (linear jumps at the start, then crawls).

## MORPH SWEEP (morph thread's BAKE TABLE)
- WaveBake.h: BakeOptions::automate hook (called every 16 samples, time from note on, negative in the preroll); passed through renderPatch. Empty = unchanged.
- WaveProgrammer.h: MODE combo gets a 4th entry "MODE: MORPH SWEEP" when MorphBake.h is present (__has_include), instead of a separate button, so the Command1 row keeps its 4+4+2+2 grid. openBakeMorph() selects it.

## Tests
KeyframeTests 14/14 (7 new domain checks), BakeTests 7/7, MorphBakeTests 8/8 (morph tree + these headers), WavetableUiTests pass under wine; MORPH SWEEP path compiles with mingw.
