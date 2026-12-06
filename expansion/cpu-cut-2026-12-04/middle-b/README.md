# Option B, middle version (candidate, 2026-12-06, cloud work). NOT APPLIED.

Plain B (modulation every 8 samples with linear ramps) was rejected: the owner picked it
out 6 of 6 times blind on the self-modulating high-CPU patch. The middle version keeps
plain B's mechanism (`controlRateMatrix`) but turns it on only when no route in the patch
is timing-sensitive. Otherwise the whole patch keeps the exact every-sample path and is
bit-identical to today.

Timing-sensitive (decided in `prepare()`, i.e. whenever the patch or a route changes):
- cross modulation in use: XMOD depth above 0, or any route to XMOD Depth, Mode or Direction;
- a route from an LFO at 5 Hz or faster, from an LFO with an edged or stepped shape (saw,
  square, pulse, stepped random), or any route into LFO Rate;
- a route from EG1 or EG2 whose attack, decay or release parameter is below .3 (faster than
  about 15 ms).

Code: `port/ExpandedEngine.h` (full file, cuts 1-6 included) or `middle-b.patch`. New engine
fields `controlRateMiddle` (macro `XSYNTH_CONTROL_RATE_MIDDLE`, default false) and the
derived `controlRateOn`. With both options off the engine is bit-identical to the current
candidate (golden hashes, 44 cases checked).

## Results (`results/`, cloud GCC build, render harness `../cloud/MiddleBRender.cpp`)
| Scene | Middle B | Difference vs every sample | Render time |
|---|---|---|---|
| 1 high-CPU patch, one note (the one heard 6/6) | off (cross mod) | bit-identical | same |
| 2 song patch melody | on, no routes | bit-identical | same |
| 3 worst case, 64-member chord | off | bit-identical | same |
| 4 fast LFO at max rate | off (10 Hz) | bit-identical | same |
| 5 zero-attack percussion | off (fast EGs) | bit-identical | same |
| 6 slow LFO unison pad (0.8 Hz to cutoff and wave position, slow EG2) | on | 97 dB below the signal | -10% |
| 7 vibrato edge case (4.5 Hz LFO to both pitches, EG1 just over 15 ms) | on | 17 dB below (phase drift of the vibrato, spectrum and loudness unchanged within 0.1 dB) | -13% |
| 8 plucked sequence (EG2 just over 15 ms to cutoff, EG1 to pitch) | on | 20 dB below; first 5 ms up to 0.15 dB louder; note starts on the same sample | -20% |

So the saving only exists on patches whose routes are all slow; the patch types that
were audible with plain B (and the worst case) get no saving and no change.

## Blind listening
18 trials (scenes 6, 7, 8 x 6 trials), 24-bit WAV, B on X in 3 trials and on Y in 3 per scene.
The clips and the answer key are in the project's shared files, not in git.
Built by `../cloud/make_blind.py` from the render output (fixed shuffle seed 20261206).
