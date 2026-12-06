# Xsynth 2000 CPU cut, 2026-12-04/05: report

## Result
The candidate bundle (not installed) uses 15% to 80% less CPU than the installed plugin, depending on the patch. Every cut is bit-for-bit identical in sound except the two you approved (32-member voice maximum, stopping inaudible release tails) and the earlier sine polynomial (one step of the 32-bit float output).

The 5% target is not reachable on one core. With 32 unison members playing, the engine alone uses about 70-85% of one core of the Ryzen 5 PRO 5650U before any modulation route; each member is a full voice (two wavetable oscillators, two filters, envelopes, distortion history). Getting near 5% needs one of the decisions listed below.

Candidate: `<cpu-cut>\build\VST3\Release\Xsynth 2000.vst3`
SHA-256 of `Contents\x86_64-win\Xsynth 2000.vst3`: `551b1742c190eff1a515b74abac7eec8c017fb032104e249f78760a9f4a17fce`

## Before and after (percent of one core, 48 kHz, 256-sample blocks, mean of block times)
Old = the installed plugin (2026-11-08 matrix candidate). Old and new were measured in the same run, alternating block by block, pinned to one core. Log: `<cpu-cut>\logs\52-final-audit.log`, figures `...\final-result.csv`.

| Scene | Old | New | Change | Sound |
|---|---|---|---|---|
| Your patch `high cpu`, one note (8 members) | 15.50 | 13.21 | -15% | identical |
| Same patch, 8-note chord (64 members old, 32 new) | 90.16 | 39.09 | -57% | half the members are not played (32 cap) |
| Song patch from `cpu spike.xrns`, two passes | 39.37 | 28.48 | -28% | largest sample difference 0.174, level 0.03-0.07 dB lower: the song briefly needs more than 32 members, so the 32 cap steals some |
| Constructed worst case (64 members old, 32 new, 12 routes, distortion mode 10) | 415.61 | 84.12 | -80% | half the members are not played (32 cap) |

## Control: same code with the 64-member maximum restored
To separate the code changes from the voice cap, the candidate was rebuilt with only the 64-member maximum put back (`logs\55-cap64-control.log`, one repeat). Against the installed plugin: one note -16%, 64-member chord -26%, song -23%, 64-member worst case -61%; output bit-identical in every scene except the song tail (largest difference 4.88e-06, -106 dBFS, from tail-stopping). So every audible difference in the table above comes from the 32-member cap you chose, and nothing else.

## Stress test of every modulation routing (32 members)
Harness: `<cpu-cut>\source\tests\CpuCutRoutes.cpp`. Patch: 4 held notes x 8 unison = 32 members, Feedback Fold distortion, 4 LFOs with modifiers.
- Exactness: every destination from 3 sources at 2 signs, plus 24 random 12-route patches, at two distortion modes: 396 checks, all bit-identical between the fast shared path and the per-member reference (`logs\45-check-fix6-all.log`, `logs\46-check-fix2-all.log`). This check found one real bug in my sharing extension (VCF Type and Slope routes), fixed before the final build.
- Timing (`logs\50-routes-final.csv`, 77 cases): no route 81% of one core; median route 86%; heaviest single routes are VCO 1/2 Wave (about 116%), which must run per member; a 12-route patch 136%. Before this round the worst routes were about 230% and 12-route patches about 275%.

## What changed in this round (all kept)
1. Voice maximum 64 -> 32 members (your decision).
2. Members whose release tail has fallen below audibility stop early (your approval). Largest difference 4.88e-06 (-106 dBFS), only in the song; saves 2.4% to 15% offline. Figures: `tail-stopping\tail-stopping.csv`.
3. The shared-note fast path (one control evaluation per note instead of per member) now also covers filter, curve and loop destinations. Bit-identical.
4. Sine Fold, Feedback Fold, Soft Clip and Harmonic distortion process four members at once with SSE. Bit-identical.
Earlier (2026-12-04): Harmonic distortion without `std::pow` (identical) and a polynomial sine in the folding modes (difference 1.9e-07). Every attempt, kept or rejected: `EXPERIMENTS.md` in this folder.

## Decision 1 (modulation every 8 samples): worst case in plain words
Still off in the main candidate. A separate candidate with it on, built from the current source, is at `<cpu-cut>\work\build-ctrlrate\VST3\Release\Xsynth 2000.vst3` (not installed). On top of this round's other cuts it now saves less than before: one note -9.7%, 8-note chord -15.1%, worst case -13.0%, song unchanged (same run, `logs\60-ctrlrate-vs-main-audit.log`). Across the route stress test the median route goes from 30.3% to 26.2%; three routes get slightly slower (`EXPERIMENTS.md` section 10).
Worst case for the sound: the first few milliseconds of hard zero-attack hits are 0.2 dB softer, with the difference 30 dB below the sound. Fast LFOs at maximum rate differ 64 dB below the sound. Patches without matrix routes are identical. Big self-modulating patches differ in fine waveform detail by about as much as playing the same note 1 sample later. Note timing at -40 dBFS moves by at most 1 sample (0.02 ms) on percussion and 4 samples (0.08 ms) inside a dense chord. It fails one existing test by design (the test asserts modulation follows the LFO on every sample). Listening examples and measurements: `<cpu-cut>\decision-1-examples-2026-12-05\README.md`.

## Worker threads (prototype built and checked, 2026-12-05; separate candidate, not applied)
A working prototype splits the members of one patch across helper threads with one sync point per sample (source `work\threads-src`, switch `XSYNTH_WORKER_THREADS`). Exactness: 433 cases at 1 and 3 helpers, all bit-identical to the one-thread engine (`logs\79*`). Timing (`logs\80*`, wall time as % of real time, total CPU in brackets): worst case without routes 80.1% on one thread, 68.3% (122%) on 2 threads, 46.4% (159%) on 4; a 12-route patch 139.7%, 120.1%, 87.2% (267%). So 4 threads cut the busiest core by about 35-45%, 2 threads only 5-25%, because a sync point every sample is expensive; syncing every 64 samples is the next design step if you want threads. Its first full build hung inside the Steinberg validator (a helper started during a quick on/off could sleep forever); fixed in source, rebuild and re-check running (`logs\95*`). Details: `EXPERIMENTS.md` section 12.

Earlier upper-limit measurement:
Offline, on this laptop chip, worst-case patch: today one core carries 26.6% of real time; splitting the 4 notes over 2 threads gives 17.8% on the busiest core, over 4 threads 14.7%. Total CPU across cores rises about 2.2x. The notes are balanced (each alone 7.6%); 4 threads reach only 2.1x because the chip lowers its clock with 4 cores busy. A desktop chip would do better. Design, including what couples the notes and when it falls back to today's path: `<cpu-cut>\WORKER-THREADS-DESIGN.md`.

## What it would take to get near 5% (your decisions; none applied)
- Worker threads: about -45% on the busiest core at the worst case on this machine, more on desktop chips; total CPU goes up. Risky in hosts that already spread tracks over all cores.
- Modulation every 8 samples (decision 1): -10% to -15% now.
- Lower unison per note, shared filter state between members, removing per-member Direction, single-precision distortion: each roughly 10-20% on patches that use it, each changes the sound. Not approved.
Threads plus modulation every 8 samples would put the worst case near 13% of the busiest core on this machine (in the thread measurement, where today is 26.6%). 5% at 32 members of the worst-case patch is not reachable without changing the sound substantially; in the same measurement run one note of the high-CPU patch is 6.2%, the song 13.0% and the worst case 38.8% of one core.

## Checks of the final candidate
- DSP gate: reference validation 18 groups passed, 0 failed (`logs\53-dsp-reference-validation.log`); the gate's own test subset 7 passed and 11 not built by the gate target list (same as before this round, `logs\28a-dsp-gate.log`); all 11 run and pass in the full test run below.
- Full build with the Steinberg validator: 47 tests passed, 0 failed (`logs\51b-build-all.log`).
- Native tests: 32 of 32 passed (`logs\51c-ctest-all.log`).
- Previous report kept at `work\REPORT.2026-12-04.md`.
