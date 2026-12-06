# Xsynth 2000 CPU cut: remaining work after the first session was stopped (2026-12-04, about 14:50)

The session that did this work so far (ledger name `xsynth2000-cpu-cut`) was stopped by the user's request part-way through. This file is the hand-off for what it had left. Nothing here has been independently verified by the session that wrote this file; treat the figures as the stopped session's own report.

## Hard rule from the user (verbatim, in force)
"STOP writing to C: immediately — disk is nearly full. New hard rule: write files ONLY inside <projects>. C: is not a working drive, and no other folder on D: may be written to (reading is fine). This includes builds, temp files, caches, copies, worktrees, logs and SDK copies; point TEMP/TMP and build dirs into your project folder under <projects>."

Set TEMP and TMP to a folder inside `<cpu-cut>\` before any build or test. The stopped session's own writes to C: were never audited: check (CMake, compiler, test and validator temp output under `C:\Users\<user>\AppData\Local\Temp`), list what you find with sizes, and delete nothing without the user's approval.

## Where things are
- Work folder: `<cpu-cut>\`
- Read first: `REPORT.md`, `EXPERIMENTS.md`, `STATE-NOTES.md` in that folder, and `<expansion>\.goal\GOAL.md` (the stopped session's checklist; its `OWNER` file names that session, so take ownership or rewrite it).
- Source being changed: `...\cpu-cut-2026-12-04\source\` (engine in `source\port\`). Baseline it was copied from: `<expansion>\artifacts\lfo-modifier-matrix-implementation-2026-11-08\source`.
- Measuring harness: `...\cpu-cut-2026-12-04\source\tests\CpuCutAudit.cpp` (old and new plugin alternate block by block, pinned to one core, 48 kHz, 256-sample blocks).
- Candidate bundle (modulation per sample, exact): `...\cpu-cut-2026-12-04\build\VST3\Release\Xsynth 2000.vst3`
- Listening bundle (modulation every 8 samples): `...\cpu-cut-2026-12-04\option-control-rate-modulation\Xsynth 2000.vst3`
- The user's reproduction files: `<projects>\Xsynth\high cpu.XseDev`, `<projects>\Xsynth\cpu spike.xrns` (decoded copies in `...\cpu-cut-2026-12-04\repro\`).
- Logs: `...\cpu-cut-2026-12-04\logs\`. Logs 15 to 20 (`15-dsp-gate.log` ... `20-ctest-all.log`) were written in the last stretch before the stop and have NOT been read by anyone else. A folder `...\source\build-dsp-gate` was being built when the session was stopped, so it may be half-finished: rebuild it rather than trust it.

## State when stopped
Kept cuts (in the candidate): fifth power by multiplication in the Harmonic distortion mode (bit-identical); polynomial sine in Sine Fold, Feedback Fold and Comb (largest difference 1.9e-07). Result, percent of one core: `high cpu` one note 19.66 -> 17.32; 8-note chord (64 members) 112.02 -> 93.55; song patch 47.96 -> 45.56; constructed worst case 512.07 -> 508.01.
Built but not applied: modulation every 8 samples with linear ramps (`controlRateMatrix` in `source\port\ExpandedEngine.h`, default false). Saves a further 22% / 31% / 4.6% / 37% in the same four scenes.
Not finished: DSP gate, native tests, Steinberg validator on the final candidate; work-order entry; everything under "Remaining work" below.
The 5% target is not reachable at 64 unison members without changing sound or features (each member costs about 1.2 to 1.5% of a core).

## The user's decisions (2026-12-04, typed in chat)
Decision 1, modulation every 8 samples: NOT decided. The user's words: "first, please just tell me the worst case scenario and also produce worst case examples", and later "im still not sure about decision 1 or its effects. how typical would that kind of cutting me in a high quality synth plugin? woudl it effect rhythmic percision?" Leave `controlRateMatrix` off in the candidate.
Decision 2, what to trade towards 5%: "A. i dont know how C will sound". A = stop unison members whose tail has decayed below audibility: approved, do it. Lowering the maximum unison count: not chosen. The further cuts the report lists (shared filter state between members, no per-member Direction, single-precision distortion): NOT approved; the user does not know how they sound.
Earlier standing decision recorded in GOAL.md: changes that cannot be heard may be applied without asking, each with its measured largest difference recorded; audible or feature-removing changes are asks.

## Remaining work, in order
1. Finish verification of the current candidate: DSP gate (`validate-dsp.ps1` via `build.ps1`), native tests, Steinberg validator. Read logs 15 to 20 first to see what already passed or failed.
2. Decision 1 material for the user:
   a. State the worst-case scenario in plain words with measurements: which patch settings make every-8-samples modulation differ most (fast LFO rates, zero-attack envelopes, cross-modulation, per-member routes), and by how much.
   b. Answer with measurements whether note timing is affected: is a note's start (oscillator start, envelope start, first-sample modulation value) still placed on the exact sample, or quantised to the 8-sample grid? Is the grid aligned to each note's start or to the host block (the second gives up to 0.17 ms of jitter between notes)? Measure the onset position of the same note at 8 different sample offsets within a block, per-sample build against every-8 build, and report the spread.
   c. Report which signals move to the 8-sample rate. If amplitude envelopes are among them, measure a variant that keeps envelopes per sample and only moves LFOs and matrix routes to the 8-sample rate (CPU saving and difference figures), since that is the usual compromise.
   d. Render listening pairs as WAV into `...\cpu-cut-2026-12-04\decision-1-examples\`: per-sample against every-8-samples, level-matched, plus a difference file for each pair, for at least the `high cpu` patch, the song patch, the constructed worst case, a fast-LFO patch at maximum LFO rate, and a short percussive zero-attack patch. Add a `README.md` there listing each file, what to listen for, and the measured figures. Note in it that free-running cross-modulated patches give large difference files even when they sound the same, so the difference file overstates the change for those.
3. Decision 2, option A: stop members whose tail is below audibility. State the threshold and how it is detected (it must not cut a member that a slow LFO or envelope would bring back up), measure the same four scenes, report any change to tails with the largest difference, and keep it only if the gate, tests and validator pass.
4. For the not-approved cuts (shared filter state, no per-member Direction, single-precision distortion): do not apply. If cheap, render one listening pair and one measured saving for each into `...\cpu-cut-2026-12-04\decision-2-examples\` so the user can hear them. This step is the previous coordinator's suggestion, not something the user asked for in those words; skip it if it is large.
5. Update `REPORT.md` and `EXPERIMENTS.md`, add the entry at the top of `<expansion>\artifacts\master-development-review\WORK-ORDER.md`, leave an uninstalled candidate bundle. Put any question for the user in `<expansion>\.inbox\incoming\` under your ledger name.

## Rules
No install, no publish, no commit, no push. Build with CMake "Visual Studio 18 2026" x64, `--parallel 1`. Minimise PowerShell calls. Do not repeat the rejected experiments listed in `EXPERIMENTS.md` and `GOAL.md`. Project rules: `<xsynth-root>\AGENTS.md`.
