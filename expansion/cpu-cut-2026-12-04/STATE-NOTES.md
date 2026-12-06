- USER DECISION typed in session chat 2026-12-04: "it is not possible to hear the dsp changes needed, then that could be acceptable." Meaning (my reading): DSP changes with no audible effect may be applied without asking (fast sine, float distortion, control-rate modulation with interpolation, etc.), each with its measured maximum difference recorded; audible or feature-removing cuts remain asks.
NOTE (2026-12-04): starting a continuation session was refused, so the original session xsynth2000-cpu-cut continues this work itself. Ledger name stays xsynth2000-cpu-cut; asks file is .inbox/incoming/xsynth2000-cpu-cut.md; the entry xsynth2000-cpu-cut-2 was closed unused. The distortion-mode survey of the worst case was stopped after mode 0 (log: logs/03-baseline-partial-survey-stopped.log). Plugin build with the pow change: logs/06-build-plugin-pow.log (background). Next: paired harness run of the candidate DLL, then controlBase cuts.
# Task: Continue the Xsynth 2000 audio-thread CPU cut (part 2: apply cuts, verify, bundle, report)

## Goal
User's words (2026-12-04): "mercilessly reduce cpu, especially on unison but across every possible high calculation modulation routing, etc. across the entire plugin brutally reduce cpu until this synth runs 5% or less at max"; "i want to work on xsynth 2000, not normal xsynth". Reduce audio-thread CPU of the Xsynth 2000 VST3 until worst case is 5% or less of one core at 48 kHz / 256-sample blocks, or report the lowest figure reached and what further cuts would cost in sound or features.

## Done when
- One before/after table (48 kHz / 256, percent of one core) for the user's two repro patches and the constructed worst case, from the harness below, plus the hotspot profile justifying each change.
- Either 5% or less, or a plain statement of the floor, what the remainder is spent on, and which further cuts change sound/features (those go to the user as choices, NOT applied).
- DSP gate (`validate-dsp.ps1`), native tests (ctest), Steinberg validator pass, or every audible/numeric difference listed.
- New uninstalled candidate bundle under `<cpu-cut>\build\VST3\Release\`.
- `EXPERIMENTS.md` (every attempt incl. rejects) and `REPORT.md` in `<cpu-cut>\`.
- Short entry at the top of `<expansion>\artifacts\master-development-review\WORK-ORDER.md`.
- Asks for the user written to `<expansion>\.inbox\incoming\xsynth2000-cpu-cut-2.md`, then `node "<home>/.claude/tools/work.js" done xsynth2000-cpu-cut-2 "<summary>"`. Final message 1-2 lines, result first.

## Context
- You are a child session. No review.js. Your parent in the ledger is `xsynth2000-cpu-cut` (the session that wrote this brief).
- Hard constraints: do not install, publish, commit or push (not a git repository). Do not edit the public checkout. Work only in `<cpu-cut>\source`. Sound-changing or feature-removing cuts need the user's decision: list them as asks, do not apply. Bit-exact cuts and cuts whose numeric difference is far below audibility (state the measured max difference) may be applied.
- Goal file with checklist: `<expansion>\.goal\GOAL.md` (a Stop hook keeps the session going while unchecked items remain; line 1 `STATUS: DONE` or `STATUS: BLOCKED - <q>` stops it).
- Baseline = 2026-11-08 matrix candidate = installed plugin (SHA256 AE896023...). Baseline DLL: `<expansion>\artifacts\lfo-modifier-matrix-implementation-2026-11-08\build\VST3\Release\Xsynth 2000.vst3\Contents\x86_64-win\Xsynth 2000.vst3`.
- Already rejected in earlier work, do not repeat without a materially different design: whole-program LTO, generic Ob3, forced table-reader inlining, frame-choice cache, bounded-wrap, identity-root, detune memoization, four-lane clocks, eight-member shared frame/context kernel, Direction HOLD kernel reuse, AVX2 gather, hot member field reordering, compact distortion history, mode kernels, 64-frame tiling, VCF A key-tracking cache.
- Outside the musical contract unless the user decides (make these asks, with estimated saving): control-rate modulation (e.g. matrix/LFO control every 8 or 16 samples with interpolation), float instead of double distortion, lower member capacity, shorter release / tail gating, removing Direction, shared nonlinear filter histories.

### Baseline measurements so far (same DLL as old and new; exact output match confirmed; a build ran concurrently, so re-measure in the final paired run)
| Scene | mean | p95 | worst |
| --- | ---: | ---: | ---: |
| User repro patch `high cpu.XseDev`, one note (unison 8) | 18.3% | 21.4% | 24.1% |
| Same patch, 8-note chord (64 members) | 91.7% | 113.5% | 122.5% |
| Repro song patch, the song's note pattern, two passes | 41.7% | 67.3% | 77.2% |
| Constructed worst case, 64 members, 12 routes, both filters, distortion off | 419% | 511% | 546% |
Worst-case scenes with distortion modes 1-10 were still running when this brief was written: see `...\cpu-cut-2026-12-04\logs\03-baseline.log` and `...\cpu-cut-2026-12-04\baseline.csv` (rerun if incomplete; each worst scene takes about 2 minutes).
Plain consequence: the worst case is about 84 times over the 5% target. 5% is not reachable with bit-exact cuts; the report must say so and give the floor plus the priced list of sound-affecting options.

### What the patches are
- Repro patch: unison 8 (id 82=1), detune .84, 64 voices, cross-mod mode .5 with Direction on and depth 1, distortion mode 3 (Harmonic) drive .68, two LFO1 matrix routes (slot 0 to XMOD depth; slot 1 to an expanded destination), long EG1 release (id 12=1).
- Song patch: unison 4, distortion mode 6 (FeedbackFold) drive 1 placed PRE, resonance .97, no matrix routes, release .82.

### Profile (sampling, engine level; file `...\cpu-cut-2026-12-04\profile-baseline-by-function.txt`, cases -1/-2 = repro patch 1 note / 8 notes, -3/-4 = song patch 1 / 8 notes, 10/6/3 = worst case by distortion mode)
- Repro patch: `xs::distortion::process` 23% (almost all on `Distortion.h` line 56, `std::pow(u,5)`), `renderDirectionBatch` 14.5%, `controlBase` 12-13% (runs per note per sample whenever any route is active), `analyticBatch` 6%, `next` 6%, `filterBatch` 3.5%, `fullBatchReady` 3.3%.
- Song patch: `distortion::process` 20% (line 59, `std::sin` in FeedbackFold), `renderStableBatch` 16.5%, `filterBatch` 7.5-9.4%, `next` 7%, `analyticBatch` 6-7%, `envelopeLegacy` 5%, `finishVoice` 4.7%, `advanceSharedNote` 4%, `controlBase` 4%, `fullBatchReady` 4%.
- Worst case: runs the scalar per-member path (`renderVoicePath`, `table::Oscillator::Head::read` 13%) because per-member routes (LFO to unison detune, note random) block sharing; `controlBase` 28-30% (per member per sample), `updateFilterSteps` 4%, `envelopeLegacy` 4%, `filterHistory` 3%, `refreshLfoModifierFeedback` 2-3%, `secondaryControl` 2.4%.

### Change already made (not yet built into a plugin or measured)
- `source\port\Distortion.h` line 56: `16*std::pow(u,5)` replaced by `u2=u*u; 16*(u2*u2*u)`. Not guaranteed bit-exact (last-bit double differences possible); measure max difference with the harness and record it. Expected to remove most of the 23% on the repro patch.

### Ranked candidate cuts (largest first; verify each with the paired harness, keep or revert, log in EXPERIMENTS.md)
1. Distortion math: pow fix (done); cheaper sine for SineFold / FeedbackFold / Comb (numeric difference: measure; if above about 1e-6 make it an ask); avoid double sqrt/div where exact alternatives exist.
2. `controlBase` per note per sample when routes are active: skip work for destinations with no active route, hoist per-engine invariants out of the per-note loop, cache `exp2`/`pow` results when their inputs did not change between samples (bit-exact if keyed on exact input equality). In the worst case it runs per member: find why members cannot share one note-level control evaluation when only the per-member destinations (detune, random) differ.
3. Scalar fallback in the worst case: let batched rendering survive per-member routes (per-member detune/balance are already vectors in the batch paths).
4. `fullBatchReady` / `selectSharedNotes` / `advanceSharedNote` per-sample checks (3-4% each): evaluate on change only.
5. `envelopeLegacy`, `finishVoice`, `lfo`, `refreshLfoModifierFeedback`: per-sample overhead, look for change-driven evaluation.
6. Sound-affecting (asks only): control-rate modulation, float distortion, tail gating.

## Relevant files
- `<cpu-cut>\source\port\ExpandedEngine.h` (1420 lines; engine, `next()`, `controlBase` about lines 540-630, batch renderers 940-1140), `DualVcf.h`, `Distortion.h`, `SharedNote.h`, `TableOscillator.h`, `Plugin.cpp`.
- `...\source\tests\CpuCutAudit.cpp` (paired actual-VST3 timing harness), `...\source\tests\CpuCutWorst.h` (worst-case patch), `...\source\tests\CpuCutSampling.cpp` (sampling profiler). CMake targets `cpu_cut_audit`, `cpu_cut_sampling` (added to `...\source\CMakeLists.txt` lines 214-221).
- `...\cpu-cut-2026-12-04\repro\high-cpu.XseDev` and `...\repro\cpu-spike-song-patch-document.XseDev` (use this trimmed one; the untrimmed `cpu-spike-song-patch.XseDev` does not decode).
- `...\cpu-cut-2026-12-04\BASELINE-PORT-HASHES.txt`, `...\logs\` (keep all logs, number new ones from 06).
- Earlier brief: `<expansion>\.handoffs\done\2026-12-04-1320-xsynth2000-cpu-reduction.md`.

## Steps / plan
1. (done) Baseline copy, harness, profiler, baseline numbers, profile.
2. Build the plugin target with the pow change, run the paired harness, record. Then work down the ranked list, one change at a time.
3. Run DSP gate, ctest, validator; fix or list differences.
4. Final paired run (repeats 5, with `survey`), profile of the candidate, REPORT.md, EXPERIMENTS.md, work-order entry, tick GOAL.md, asks file, work.js done.

## Gotchas
- Commands (Bash tool, absolute paths; `cd` in Bash changes the session directory):
  - Build a target: `"C:/Program Files/CMake/bin/cmake.exe" --build "<cpu-cut>/build" --config Release --target Xsynth2000 --parallel 1 > logs/NN-name.log 2>&1` (plugin target `Xsynth2000`; a full build also runs the validator; run long builds in the background). The build folder is already configured with `-DVST3_SDK_ROOT="<xsynth-root>/external/vst3sdk"`; do not use `build.ps1` for configure in this copy (its default SDK path is wrong here), but do run `validate-dsp.ps1` from the source folder as the gate.
  - Harness: `build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev "<baseline DLL>" "<candidate DLL>" result.csv 3 [survey]` (without `survey` only distortion mode 10 is run for the worst case; add scenes for modes 3 and 6 if useful). It prints old/new mean, p95, worst as percent of one core and the count and maximum of differing samples.
  - Profiler: `build/Release/cpu_cut_sampling.exe out.csv repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev` (about 25 s), then aggregate by function.
  - Tests: `ctest --test-dir build -C Release` (needs the full build first).
- Do not run builds while a timing run is in progress.
- No python on this machine; use node for scripts. Minimise PowerShell calls. Machine: Ryzen 5 PRO 5650U.
- The harness's `Runtime::process()` rejects non-identical left/right; the audit times `processor->process` directly instead.
- User style: concise, full absolute paths, plain words, no emojis. Consult `<projects>\TECH-WIKI` only if needed (it has no notes on this CPU work yet; record the final findings in `project-knowledge\` there).
- At about 150k context, hand off again the same way.
