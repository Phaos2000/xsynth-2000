# Xsynth 2000 CPU cut, 2026-12-04: every attempt, kept or rejected

All figures are percent of one processor core at 48 kHz with 256-sample blocks, measured through the real VST3 with the paired harness `<cpu-cut>\source\tests\CpuCutAudit.cpp` (old and new plugin alternate block by block in one process, pinned to one core, per-block minimum over 3 repeats). "Old" is always the installed plugin (the 2026-11-08 matrix candidate). The harness also counts output samples that differ between old and new and the largest difference.

Scenes:
- one note: the user's patch `high cpu.XseDev`, one note (8 unison members).
- chord: the same patch, 8 notes held (64 members).
- song: the patch from `cpu spike.xrns`, the song's own note pattern, two passes.
- worst: constructed 64-member patch with 12 matrix routes (including per-member ones), both filters, 4 LFOs, distortion mode 10.

## Baseline (old against old, log `logs\03-baseline.log`, `baseline.csv`)
one note 18.3, chord 91.7, song 41.7, worst (distortion off) 419.

## 1. Fifth power without `std::pow` in the Harmonic distortion mode: KEPT
`source\port\Distortion.h`, Harmonic case: `16*std::pow(u,5)` became `16*(u2*u2*u)` with `u2=u*u`.
Why: the profile showed 23% of the user's patch inside this one library call.
Result (log `logs\07-pow-cut.log`, `pow-cut.csv`): one note 18.69 -> 16.56 (-11.4%), chord 113.59 -> 94.69 (-16.6%), song and worst unchanged (they do not use this mode). Output: 0 differing samples in all four scenes.

## 2. Polynomial sine in the three folding distortion modes: KEPT
`source\port\Distortion.h`: new `foldSin` (two-part pi reduction, degree-15 odd polynomial, error below 1e-11) replaces `std::sin` in Sine Fold, Feedback Fold and Comb.
Result (log `logs\09-sine-cut.log`, `sine-cut.csv`, cuts 1+2 together): one note 19.66 -> 17.32 (-11.9%), chord 112.02 -> 93.55 (-16.5%), song 47.96 -> 45.56 (-5.0%), worst 512.07 -> 508.01 (-0.8%).
Output: song scene 35410 samples differ, largest difference 1.86e-07 against a peak of 0.41 (about 127 dB below the signal: one step of the 32-bit float output). Other scenes 0 differing samples. Treated as not possible to hear under the user's decision of 2026-12-04.

## 3. Modulation evaluated every 8 samples with linear ramps between: BUILT, MEASURED, NOT APPLIED (user decision needed)
`source\port\ExpandedEngine.h` (`controlTick`, switch `controlRateMatrix`), `RetirementLanes.h`, `SharedNote.h`. When the patch makes the engine evaluate its whole control path on every sample, this variant evaluates it on the existing 8-sample ticks only and moves every modulated destination linearly in between.
Result (logs `logs\11-controlrate.log` with 3 repeats, `logs\13-controlrate-bands.log` with octave-band levels; cuts 1+2+3 together): one note 19.36 -> 15.11 (-22%), chord 114.20 -> 78.62 (-31%), song 49.50 -> 47.25 (-4.6%, same as cut 2 alone), worst 554.24 -> 346.66 (-37%).
Output: the waveforms no longer match at all (one note: largest difference 0.80 against a peak of 0.50; chord 2.35 against 1.54; worst 1.30 against 0.81). Level per octave band over the whole render moves by up to 0.74 dB (one note, below 100 Hz), 0.49 dB (chord) and 1.25 dB (worst). The patch is cross-modulated and free-running, so a timing shift of a few samples sends the oscillators onto a different path; the difference may be no more than that, but the numbers cannot show it is inaudible.
Decision: switch left OFF in the candidate (`controlRateMatrix=false`, original per-sample behaviour, exact). A separate bundle with it ON is kept for listening at `<cpu-cut>\option-control-rate-modulation\Xsynth 2000.vst3` (SHA256 17E0065E...). Raised as an ask.

## 4. Stopping members whose release tail is below audibility: KEPT (user approved, 2026-12-05)
A member in release whose output stays below the stop threshold is retired early. Measured offline (`tail-stopping\tail-stopping.csv`): largest sample difference 4.88e-06 (-106 dBFS, 99 dB below the peak), only in the song scene; every other scene bit-identical. Time saved 2.4% (one note) to 15% (song melody). Plugin timing (`logs\26-tail-timing.log`, `logs\27-tail-vs-pretail.log`, `tail-stopping\cpu-result.csv`): song -6% to -11% against the build without it.

## 5. Voice maximum 64 -> 32 members: KEPT (user decision, 2026-12-05)
`source\port\ExpandedEngine.h`: `XSYNTH_MEMBER_CAPACITY` 32. Notes beyond 32 members steal, as with any voice limit. This is the only change in the candidate that alters patches which play more than 32 members at once (see section 8).

## 6. Shared-note fast path extended to more modulation destinations: KEPT (bit-exact)
`source\port\ExpandedEngine.h` (`fullBatchReady`), `source\port\SharedNote.h`. Unison members of one note are driven from the leader's control state when every route keeps them identical; this was extended to filter, curve and loop destinations (23, 24, 25, 26, 33, 37, 38).
Bug found by the new route checker and fixed: VCF Type (23) and VCF Slope (24) routes were not bit-exact on the shared path (logs `34-check-share.log`, `36-check-dist6.log`, `37-check-dist2.log`: three routes differed, largest 1.63), because the control tick can switch a discrete filter choice on any sample. Fix: routes to 18, 19, 23 or 24 always take the per-member path (`fullBatchReady`, line 963). After the fix all 396 checks (every destination x 3 sources x 2 signs, plus 24 random 12-route patches, at distortion modes 6 and 2) are exact: `logs\45-check-fix6-all.log`, `logs\46-check-fix2-all.log`.
Effect (route harness, 32 members): the worst single routes fell from about 230% to 80-117% of one core, 12-route patches from about 275% to about 130%.

## 7. Four-lane SIMD distortion for Sine Fold, Feedback Fold, Soft Clip and Harmonic: KEPT (bit-exact)
`source\port\DistortionEngine.h` (`distortedBatch<N>`), called from `source\port\DualVcf.h` (`networkBatch`). Same operation order as the scalar code, so the output is identical (logs `48-check-softclip.log`, `49-check-harmonic.log`, 36 routes each, all exact; plus the full checks above). Previous version kept at `work\DistortionEngine.pre-modes.h`.

## 8. Final candidate against the installed plugin (`logs\52-final-audit.log`, `final-result.csv`)
| Scene | Old mean | New mean | Change | Output |
|---|---|---|---|---|
| "high cpu" patch, one note (8 members) | 15.50% | 13.21% | -15% | identical |
| same patch, 8-note chord (64 members old, capped to 32 new) | 90.16% | 39.09% | -57% | differs: half the members are not played (voice cap) |
| song patch, two passes | 39.37% | 28.48% | -28% | largest difference 0.174, level -0.03 to -0.07 dB per octave band (from the 32 cap: the song briefly needs more than 32 members) |
| constructed worst case (64 members old, 32 new, distortion 10) | 415.61% | 84.12% | -80% | differs: voice cap |

Control (`logs\55-cap64-control.log`, `work\cap64-control.csv`): the same source rebuilt with the 64-member maximum restored (old `ExpansionParameters.h`, `XSYNTH_MEMBER_CAPACITY=64`, build `work\build-cap64`). One note -16%, chord -26%, song -23%, worst -61%; every scene bit-identical except the song tail (4.88e-06, tail-stopping). All other differences in the table come from the 32 cap.

## 9. Route stress test of the final candidate (`logs\50-routes-final.csv`)
32 members, Feedback Fold distortion, every destination from LFO 1 and every source into VCF Cutoff, one route at a time, plus one 12-route patch. 77 cases: median 85.9% of one core, worst 135.9% (the 12-route patch); single worst routes VCO 1/2 Wave (about 116%, these must run per member). No-route base 81.4%. This run was slower overall than the earlier ones (machine load), so compare within the file.

## 10. Modulation every 8 samples rebuilt on the current candidate: SEPARATE CANDIDATE, NOT APPLIED (2026-12-05)
Built from the same source with `-DXSYNTH_CONTROL_RATE_DEFAULT=true` (the default in `source\port\ExpandedEngine.h` is now behind that macro, still false; no change to the main candidate). Bundle: `work\build-ctrlrate\VST3\Release\Xsynth 2000.vst3` (`logs\57-ctrlrate-build.log`).
- Paired audit, main candidate against this one, same run (`logs\60-ctrlrate-vs-main-audit.log`, `work\ctrlrate-vs-main.csv`): one note 6.24% -> 5.64% (-9.7%), 8-note chord 18.48% -> 15.70% (-15.1%), song 13.01% -> 13.08% (identical audio, no matrix routes), worst case 38.77% -> 33.72% (-13.0%). The earlier option (built on the 2026-12-04 source) saved 22-37%; the round's other cuts already took most of that ground.
- Absolute figures in this run are about 2.2x lower than in `logs\52-final-audit.log` for the same main bundle (worst case 84% then, 39% now): the machine is running at a higher clock now (power or thermal state). Only same-run ratios are comparable.
- Route timing at 32 members, same session (`logs\64-main-routes-now.log` vs `logs\61-ctrlrate-routes.log`): base 31.7% -> 28.4%, median 30.3% -> 26.2%, 12-route patch 45.5% -> 39.5%. Largest gain LFO 1 -> EG1 Curve 37.4% -> 29.5%; three routes get slower (LFO 1 -> LFO 3 Delay +4.5%, LFO 1 -> LFO Filter Depth +13%, Constant -> VCF Cutoff +23%) because the ramp bookkeeping costs more than it saves when the routed value barely moves.
- Tests: default-patch plugin audio parity across 15 rate/block cases passes (`logs\58-ctrlrate-parity.log`). `xsynth_four_lfo_routing_tests` fails by design (`logs\59-ctrlrate-lfo-routing.log`): it asserts that every routed value equals the LFO on every sample, which is exactly what this option changes. The main build passes it (`logs\63-main-lfo-routing.log`).
- Listening and timing, re-rendered on the current source (`decision-1-examples-2026-12-05\`, `logs\66-decision-render.log`): note timing at -40 dBFS moves by at most 1 sample (0.02 ms) on percussion and 4 samples (0.08 ms) inside the dense worst-case chord; patches without routes identical; fast LFO difference 64 dB below the sound; zero-attack hits 0.2 dB softer in the first 5 ms, difference 30 dB below. Self-modulating patches differ in fine waveform detail by about as much as the same note played 1 sample later.

## 11. Worker threads, upper limit measured offline: DESIGN ONLY SO FAR (2026-12-05)
Harness `source\tests\CpuThreadCeiling.cpp` (target `cpu_thread_ceiling`, `logs\67-thread-ceiling-build.log`, run `logs\68b-thread-ceiling.log`), worst-case patch (4 held notes x 8 members = 32, Feedback Fold), 256-sample blocks, wall time as % of real time on this machine (AMD Ryzen 5 PRO 5650U, 6 cores / 12 threads, 15 W laptop chip):
- A one engine, all 4 notes, 1 thread (what the plugin does today): 26.6%.
- B the same work split into 4 engines of 1 note each, run one after another: 31.0% (splitting by note costs about 15%, mostly the per-engine global work done 4 times).
- C the 4 engines on 2 threads in lock-step per block: 17.8%; on 4 threads: 14.7%.
- D each note alone on 1 thread: 7.4%, 7.7%, 7.6%, 7.6%. The notes are balanced, so the poor 4-thread scaling (2.1x instead of 4x) is not imbalance: with 4 cores busy this laptop chip lowers its clock and shares its cache, so each core runs about half as fast as with one core busy.
- Conclusion: per-note worker threads would cut the busiest core at the worst case by about 45% (26.6% -> 14.7%) on this machine, while total CPU across cores rises by about 2.2x. They cannot reach 5% at the worst case. Combined with modulation every 8 samples (-13%) the busiest core would be about 13%. Design: `WORKER-THREADS-DESIGN.md`.

## 12. Worker-thread prototype: SEPARATE CANDIDATE, NOT APPLIED (2026-12-05)
Source `work\threads-src` (copy of `source`), build option `XSYNTH_WORKER_THREADS`, build folder `work\build-threads`. Whole note groups run on helper threads inside each sample; each group keeps its own accumulator and the main thread sums them in the original order, so output is bit-identical. Helpers spin between samples (one barrier per sample).
- Exactness (`logs\79-threads-check.log`, harness `work\threads-src\tests\CpuThreadsCheck.cpp`): 433 cases, each rendered serially and threaded, with 1 helper and again with 3 helpers: 0 failures; all 41,568,000 samples per pass took the parallel path.
- Timing (`logs\80-threads-time.log`, 1 s per case, best of 3, wall time as % of real time; "total" = CPU time of all threads):
  - worst case, no route: serial 80.1%, 2 threads 68.3% (total 122%), 4 threads 46.4% (total 159%)
  - 12 routes: serial 139.7%, 2 threads 120.1% (total 202%), 4 threads 87.2% (total 267%)
  - single routes: 4 threads 51-72% against 82-96% serial.
- Reading: 4 threads cut the busiest core by about 35-45%; 2 threads only 5-25%, because the per-sample barrier (48,000 per second) costs nearly what one extra core saves. The sub-block design in `WORKER-THREADS-DESIGN.md` (one barrier per 64 samples) is the next step if threads are wanted. Total CPU across cores rises 1.5-2x either way.
- Full build 82b (Steinberg validator) hung at "Valid State Transition 32bits", validator at 0% CPU (the earlier stale run 74 showed the same hang). Cause: in `GroupWorkers.h` each helper read the barrier generation when it started; a helper that started after an immediate setActive(true) then setActive(false) had already missed the bump, slept forever, and `join()` never returned. Fix (backup `work\GroupWorkers.h.pre-racefix`): the constructor reads the generation once before spawning helpers and passes it to each, and a helper sleeps only if the generation is unchanged and stop is not set. Rebuild and re-verification: runner `work\run-threads-fix.sh`, logs `logs\95*`.

## 13. Cuts 1-3 (band choice, four-lane mixed-band table reads, LFO feedback in four SSE sums): EXACT BUT NOT FASTER (2026-12-05)
Built as build 83 (`logs\83b-build-all-retry2.log`, after one out-of-memory retry caused by other projects' builds). Native tests 32/32 (`logs\83c-ctest-all.log`), DSP reference 18/18 groups (`logs\83d-reference.log`), routes 396/396 exact in both distortion modes (`logs\84-check-6.log`, `logs\84-check-2.log`).
- Audit against the 551b candidate, same run, alternating blocks (`logs\85-cuts-vs-prev.log`): output bit-identical in all 4 scenes, but timing one note +1.5%, 8-note chord +1.8%, song -0.1%, worst case +4.0%. The PC was loaded by other projects' builds during the run, so absolute figures are higher than earlier runs, but old and new were alternated block by block.
- Route timing `logs\86-routes.csv` (no route 92.3% vs 81.4% in `logs\50-routes-final.csv`) was measured on the loaded PC and is not comparable.
- Reading: no gain from these three as a group; kept in source for now only because cuts 4-6 are stacked on top. To be isolated (each reverted from its backup, `work\*.pre-band`, `work\ExpandedEngine.h.pre-lfofb`) once the chain finishes; any that does not save time is reverted.

## 14. Cut 4, no-route fast path in controlBase: EXACT, NOT FASTER IN COMBINATION (2026-12-05)
Build 87 passed the Steinberg validator (47/47); native tests 32/32; DSP reference passed; routes 396/396 bit-identical in both distortion modes (`logs88-check-6.log`, `logs88-check-2.log`).
Audit of cuts 1-4 together against the 551b candidate (`logs89-ctrl0-vs-551b.log`): output identical (max difference 0), timing one note +4.09%, chord +3.02%, song -0.99%, worst case +5.79%. The PC was loaded by other projects builds during this run.
Cut 4 is timed alone by runner 8 (`workun-iso4.sh`, `logsC*`, audit `logsD-final-vs-noctrl0.log`) after cuts 1-3 are timed alone (runner 7). Any cut that is not faster is reverted.

## 15. Cut 5, LFO time memo: EXACT, SLIGHTLY FASTER, KEPT (2026-12-06)
Checks: validator 47/47 (logs\91b), native tests 32/32, DSP reference passed, gate tests 7 passed / 11 not built (baseline, logs\91a2), routes 396/396 bit-identical in both distortion modes (logs\92-check-6.log, logs\92-check-2.log; the mode 2 run was restarted after the 2026-12-05 pause, partial run kept as 92-check-2-partial-before-pause.log).
Timing under BUILD.lock against cuts 1-4 (logs\93-lfotime-vs-ctrl0.log): one note -1.05%, chord -2.28%, song -2.07%, worst case -3.03%; largest sample difference 0. Route timing logs\94-routes.csv.

## Rejected before any of the above (profile-driven attempts from the 2026-11 optimisation rounds, not repeated)
Link-time optimisation, /Ob3, forced inlining of the table reader, frame-choice cache, bounded wrap, identity root, detune memoisation, four-lane clocks, 8-member shared kernel, Direction HOLD kernel reuse, AVX2 gather, member field reordering, compact distortion history, per-mode kernels, 64-frame tiling, VCF A key-tracking cache. Each was within measurement noise or slower.
