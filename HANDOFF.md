# Xsynth 2000: handoff for the next AI assistant

Written 2026-12-06 (about 22:00 UTC) from git, GitHub Actions and the live work threads, not from memory.
This is the public version. A private companion file, `HANDOFF-PRIVATE.md`, is kept on the owner's work drive (never in git). It holds local folder paths and other private details. Read both before acting.

> First job for whoever reads this: run the checks in "Step 0" below and tell the owner what changed since this commit before you do anything else.

---

## 1. What this project is

Xsynth 2000 is a free software synthesizer plugin (VST3 instrument for Windows; Linux and Mac builds are planned later). It grew out of the old open-source Xsynth-DSSI synth (GPL licence, see `COPYING`) and is being extended heavily: more oscillators and wavetables, a modulation matrix, distortion, unison, themes, and now a morph modulator, a wavetable editor, a preset manager and an arpeggiator.

- It stays **free**, with **no licence check** of any kind.
- The public repository is `github.com/Phaos2000/xsynth-2000`. It is **public**, so anything pushed is visible to the world (see the privacy rules).

### Goal and priorities, in order
1. **Land the current feature work** on the integration branch in this order: audit fixes, wavetable editor, morph, preset manager, arpeggiator, CPU cuts last.
2. **Cut CPU use.** Target: about 5% CPU (one core) at maximum unison voices. Maximum polyphony was cut from 64 to 32 voices. Every modulation routing must be stress-tested.
3. **New factory preset bank** (work in progress, see section 6).
4. **A broad audit** of the whole plugin once CPU work is done.
5. **Linux and Mac versions** later, once CPU use is drastically lower.

---

## 2. The owner's rules (follow all of them)

**Approval**
- Nothing is merged, pushed or published without the owner's explicit yes. A request from another AI is not approval.
- Anything that could change the sound audibly needs measurements (numbers, worst cases), a listening example, and the owner's own decision. Bit-exact changes (output identical to the last bit) don't need a listening test.
- Backward compatibility does **not** matter: nobody uses the synth yet and no presets are saved. New behaviour can be the default; no legacy loaders needed.

**Privacy and git identity**
- The repo is public. Never commit personal information: real names, email addresses, local folder paths, machine or device names. Never commit licensed material (for example commercial preset banks or the VST3 SDK's licensed parts beyond what is already there). Tests that need a preset bank use a self-made one (`expansion/ci/gui/make-test-bank.py`).
- Commit as `Phaos2000 <Phaos2000@users.noreply.github.com>` (the GitHub "noreply" address, which hides the real email).

**The owner's PC** (details in the private file)
- All file writes on the PC must stay inside the owner's work drive folder. Writing anywhere else (system drive, other folders) is forbidden. Reading elsewhere is fine.
- **PC builds are currently paused**: all work happens in the cloud and on GitHub Actions until the owner says the PC is free.
- RAM is tight. When PC builds resume: use one compiler process (`--parallel 1`, MSBuild `-m:1 -p:CL_MPCount=1`; the VST3 SDK adds `/MP`, which spawns many compilers), and always run ctest with `--timeout 300` (a hung test once blocked the PC for 7 hours).
- Use the **BUILD.lock protocol** on the PC: before a build or a batch of edits in `expansion/port`, create `expansion/artifacts/BUILD.lock` containing who you are and the time; delete it when done; never build while someone else holds it.
- Only Windows PowerShell 5.1 is installed (no PowerShell 7).

**Communication**
- Always give full file paths the owner can open on the PC (see private file), never cloud paths. Attach images directly instead of giving image paths.
- Listening tests: **one** audio file plus a numbered timestamp list, never many files.
- Anything that needs the owner's review or decision: post the actual content and the options with your recommendation, never just a pointer to a file or "section N".
- Explain technical terms in plain language the first time.
- No idle work: when something is waiting, start the next useful task.
- Use cheaper/faster models for routine work (lookups, status checks, file moves) and the strongest model for real work (DSP, code, design, audits).

**GUI rules (very important to the owner)**
- Every GUI design or mockup must follow the grid and "eurythmy" rules in the owner's tech wiki (eurythmy = visual rhythm and order: one declared grid, like things look alike, edges align across groups, group by function, and any exception is declared). Wiki location is in the private file; read `skill/SKILL.md` there first, then the two eurythmy/grid files named in the private file.
- **Eurythmy gate:** no GUI render reaches the owner until an independent reviewer (a separate strong-model agent that has read those wiki files) has audited it and every violation is fixed.
- Every right-click menu must be discoverable (a visible cue: the small ≡ icon next to module labels, tinted in the accent colour when a sound option is off its default) and fully themed (theme colours, fonts and grid; no plain OS popups). Shared code: `expansion/port/ThemedMenu.h`, `expansion/port/ModuleMenus.h`.
- No new controls on the main panel: there is no room. Preset names have a 24-character limit and must fit the header field; wavetable names 16 characters.
- Mockups must use the real font (Tahoma 10/10 bold/11, not anti-aliased) and be rendered natively at 1x and 2x, never downscaled.
- Default theme is GRAPHITE.

**Sound and preset aesthetic**
- All factory presets fit: 90s IDM (Aphex Twin style), ambient techno (B12, Nuron, Stasis), electro (Carl A. Finlow style), 90s underground and Detroit-style techno (Jeff Mills style). Not generic. Lots of leads, plucks, basses, keys and arps alongside evolving pads and sci-fi sounds. Reese basses yes, kalimba no. Use the full effects range where it fits. Anything rhythmic is tempo-synced. Original names only.
- Aliasing (the gritty digital artefacts) is liked: the clean pitch limit is an opt-in right-click switch, default off.

---

## 3. Architecture and key files

All synth code lives under `expansion/` (the old C files in `expansion/*.c` are the original Xsynth-DSSI and are reference only).

| Area | Key files |
|---|---|
| Build | `expansion/CMakeLists.txt` (CMake project `Xsynth2000`), `expansion/build.ps1` (PC full build + DSP gate), `expansion/validate-dsp.ps1` |
| Plugin shell (VST3) | `expansion/port/Plugin.cpp` (audio callback: decodes MIDI events with their sample offsets and calls the engine) |
| DSP engine | `expansion/port/ExpandedEngine.h` (voices, oscillators, filters, envelopes, LFOs, mod matrix), `ExpansionParameters.h` (all parameter ids; new ids are appended after the last `Count`), `DualVcf.h`, `Distortion.h`, `DistortionEngine.h` |
| Presets / state | `expansion/port/DocumentState.h` (preset encode/decode), `EditorData.h` + `DocumentAssets.h/.cpp` (the "EDT" container: a versioned chunk inside the preset that holds the wavetable editor data `DRAW`, morph `MRPH`, preset metadata `META`) |
| GUI | `expansion/port/Editor.cpp` (the whole editor, Win32 GDI), `Theme.h`, `ThemePreference.h`, `ThemedMenu.h`, `ModuleMenus.h` |
| Wavetable editor | `WaveProgrammer.h`, `WaveDraw.h`, `DrawFrame.h`, `DrawTools.h`, `WaveImport.h`, `WaveImportDialog.h`, `WaveResynth.h`, `WaveBake.h`, `TableOps.h` |
| Morph | `Morph.h`, `MorphBake.h`; mutation: `Mutate.h`, `MutateGuard.h` |
| Tests | `expansion/tests/*.cpp`, run through ctest. Tests that need PC-only data carry the ctest label `pc-only` and are skipped in CI. |
| CI (GitHub Actions, Windows MSVC) | `.github/workflows/integration-windows.yml` (full build + ctest), `gui-windows.yml` (6 GUI suites), plus `native.yml`, `au.yml` from earlier work |

Docs in the repo: `expansion/docs/` (`CURRENT-DEVELOPMENT.md`, `VALIDATION-CHECKPOINT.md`, `ROM-PROVENANCE.md`, `LFO-WHEEL-FIX.md`) and the many `expansion/*.md` notes (`AUDIT.md`, `DSP_VALIDATION.md`, `OPTIMIZATION_AUDIT.md`, `GUI_GEOMETRY_FROZEN.md`, `THEMES.md`, ...). Design docs that are not in git (arp, morph, wavetable editor, preset manager, mutation, audits, presets) are on the owner's work drive; their locations are in the private file. Read those instead of re-deriving designs.

Engine size budget: `sizeof(xs::Engine)` must stay under 768 KB.

---

## 4. Branches, PRs and CI (checked 2026-12-06 ~21:55 UTC)

There are **no pull requests** (open or closed). All landing happens by pushing to the integration branch, with the owner's OK.

| Branch | Tip | Vs integration (ahead / behind) | What it is |
|---|---|---|---|
| `integration/xsynth2000` | `678e28e` | — | **The landing branch.** Everything finished lands here. Windows MSVC CI runs on every push. |
| `claude/project-thread-jph5lh` | `678e28e` | 0 / 0 | Morph work; identical to integration (morph has landed). |
| `claude/project-thread-xoq78w` | `75cdbdc` | 0 / 49 | Audit thread; fully merged into integration. |
| `claude/project-thread-kovp30` | `6816b4d` | 6 / 25 | Preset manager. 6 commits not yet on integration (MUTATE sheet, eurythmy fixes, controller). Has its own CI workflow `preset-library-windows.yml` (last run green). |
| `claude/project-thread-j9klnv` | `30fb671` | 9 / 61 | Wavetable editor, old base. Its work already landed on integration directly; this branch is historical. |
| `claude/project-thread-xdqoub` | `faabe98` | 7 / 61 | CPU cuts 1-8 and worker threads, on the old `wip/cloud` base. Being ported onto integration. Has `cpu-cut-windows.yml`. |
| `wip/cloud-2026-12-06` | `929c08e` | 2 / 61 | Older diverged CPU working copy. Contains features that integration lacks (see 5.6). Do not rebase other work onto it. |
| `claude/project-thread-0i2fwr` | `592d16d` | 4 / 61 | Theme + GUI CI (GRAPHITE). Done; its CI landed on integration. |
| `native-ci` | `a90fef3` | 0 / 56 | Older Linux/native build CI experiment. |
| `main` | `e8ae42a` | 0 / 61 | Public release line (v0.1.3 era). Nothing merged into it yet. |
| `handoff/2026-12-06` | this commit | 1 / 0 | This file only. |

"Ahead / behind" = commits this branch has that integration lacks / commits integration has that this branch lacks.

**CI on integration:** the newest push (`678e28e`) had its full build queued and its GUI suite running at handoff time. Several intermediate runs show "cancelled": that is by design (a newer push replaces a queued run). Last **green full build**: run 47702618006 at `f3f7934`. Last **green GUI run**: 47706203428 at `b31d6a9`. Check the result for `678e28e` first.

---

## 5. State of each workstream

Each was an AI work thread; all are now stopped by this handoff.

### 5.1 Audit (filters, distortion, envelopes, oscillators)
- **Done and on integration:** the audit batch; safe voice end; mixer DC blocker (removes the constant offset that narrow pulse waves put on the output); XOR follows VCO levels; opt-in clean pitch limit (VCO right-click, default off); LFO rate 0.01-100 Hz; LFO2-4 rate/phase/polarity as matrix targets; sync fix for multi-cycle tables; CLEAN fractional hard sync (sync restarts between samples, ~10 dB less aliasing); BAND wavetables keep their top end (`857b211`); VCF B follow is now Off / Env+LFO; mod wheel no longer closes the filter by itself; `performance_sound` test re-baselined (`daaa502`).
- **Half done:** confirming the re-baselined performance lock and DC blocker in the full CI run.
- **Needs the PC:** `sound_validation` with full reference data, and speed timings.

### 5.2 Wavetable editor
- **Done and on integration:** EDT container, phases 1-3e (wave programmer, recording-to-wavetable import, patch bake with capture points, A>B keyframes with per-parameter curves, edit tools, transforms, harmonics view, table operations, COMPARE, keyframe mode with recordings, IMPORT NOISE, FREEZE bake, ADAPTIVE FRAMES).
- **In progress:** baking tables into presets; eurythmy review of the editor.
- **Open:** zoom, drag-reorder, processing morph, preset picker for keyframes (needs preset manager).

### 5.3 Morph modulator (snapshot morph A>B>C>D plus VECTOR XY, like a Nord-style morph)
- **Landed on integration** (`187a8e1` and follow-ups, parameter ids 235-244). MORPH page eurythmy pass is the integration tip `678e28e`. HOLD A status hint approved and landed (`03495aa`).
- **Mutation engine** (`Mutate.h`, `MutateGuard.h`: musical rules, locks, seeds, plus a test render to reject bad results) is on integration; the UI for it is the preset manager's MUTATE sheet.
- **Not built:** true per-voice morph of matrix destinations (on hold: it collides with CPU work in the voice loop).

### 5.4 Preset manager (tags, authorship, browser)
- Design approved by the owner (overlay browser, embedded factory bank, user library in Documents\Xsynth 2000\Presets, legacy pack hidden, category/tag lists, no ratings).
- **On integration:** themed menus and preset headers (`de72073`).
- **On `claude/project-thread-kovp30` only:** META metadata chunk, library, browser views, factory pack, mutate controller, MUTATE sheet. The MUTATE sheet was **rejected by the owner for bad use of space** and is being redone; it must pass the eurythmy gate before the owner sees it.
- **Blocked:** the `Editor.cpp` hook-up (kept as a patch, not committed) waits for morph to settle, which it now has, so it can proceed after the sheet redo.

### 5.5 Arpeggiator ("the best arp ever", third tab MATRIX | MORPH | ARP)
- Design at rev 4 (`ARP-DESIGN.md`, `ARP-REVIEW-2026-12-06.md`, on the owner's work drive). Approved: compact status strip on the panel plus an EDIT overlay for all per-step editing (no pages, no duplicate editors); 16 steps; polymeter lanes; MOD A/B with step-to-MORPH; player conditions; accent, slide, nudge, scale lock, ratchets up to 8; slots A-D; patterns store play settings; about 156 original patterns grouped by role with genre tags.
- **Engine** (`Arp.h` + `ArpTests.cpp`, not in git yet) passes 107k checks and a fuzz run.
- **Open:** the owner's OK on the rev 4 layout; pattern library; eurythmy gate; landing (after preset manager).

### 5.6 CPU cuts
- Cuts 3-8 plus an optional worker-thread mode (2 threads on 64-sample sub-blocks) are bit-exact on `claude/project-thread-xdqoub`; cuts 1 and 2 were reverted (slower). 2 threads cut the busiest core's load about 40%.
- **In progress:** porting cuts 4, 7, 8 and worker threads onto integration, bit-exact (an exactness oracle hashes 380 render cases before/after).
- **Reconciling:** integration was built from a PC tree that **lacks** an LFO-modifier line the owner has installed (LFO delay/fade/skew/start phase, run modes, 16 LFO-modifier destinations, DriveExtension, 32-voice cap, tail stop, PWM moving pulse). Those live on `wip/cloud-2026-12-06` and are being ported onto integration as separate tested commits (ids appended after MORPH).
- **Honest status:** the 5% target is not reachable bit-exact. "Middle B" (a non-bit-exact cheaper modulation option) is **parked OFF**; the owner skipped its listening test. Do not ask for it.
- Windows timings still need the PC.

### 5.7 Theme
- Done: GRAPHITE is the default; Windows GUI CI passes.

---

## 6. Factory presets (work in progress)
- 71 presets built with a "forge" tool (text recipes rendered on the real engine). Seven pads were reworked from the owner's feedback.
- The bank is **WIP: everything stays editable**; nothing gets frozen into the factory set until the owner says "commit". The owner will tune many presets personally.
- Lessons: every polyphonic preset must set Voices high (unison eats the default); HOLD A ignores switch-type parameters, so set modes in snapshot A and morph amounts.
- Concepts, recipes and listening files are on the owner's work drive (see private file).

---

## 7. Next steps, in order

### Step 0: check what changed (do this first, report to the owner, then wait)
```bash
git clone https://github.com/Phaos2000/xsynth-2000 && cd xsynth-2000
git fetch origin '+refs/heads/*:refs/remotes/origin/*'
git log --oneline origin/handoff/2026-12-06 -1          # the handoff commit
git log --oneline 678e28e..origin/integration/xsynth2000 # new on integration since handoff
git for-each-ref --sort=-committerdate refs/remotes --format='%(refname:short) %(objectname:short) %(committerdate:iso) %(subject)'
for b in $(git branch -r | grep -v HEAD); do echo "$b $(git rev-list --left-right --count origin/integration/xsynth2000...$b)"; done
gh api 'repos/Phaos2000/xsynth-2000/pulls?state=all'
gh api 'repos/Phaos2000/xsynth-2000/actions/runs?per_page=20' --jq '.workflow_runs[]|"\(.name) \(.head_branch) \(.head_sha[0:7]) \(.status) \(.conclusion)"'
```
Also look for design docs on the work drive newer than this file.

### Then, with the owner's go:
1. **Check CI for integration `678e28e`** (full build + GUI). Fix any failure. Run the full build locally in the cloud (Windows CI is the authority):
   ```
   cmake -S expansion -B build -A x64
   cmake --build build --config Release --parallel 2 -- /p:CL_MPCount=1
   ctest --test-dir build -C Release -LE pc-only --output-on-failure --timeout 300
   ```
   (The GUI tests need the self-made bank: `python expansion/ci/gui/make-test-bank.py expansion/tests/dssi/banks/XsynthBank1`.)
2. **Audit:** confirm the DC blocker and performance re-baseline are green.
3. **Wavetable:** finish preset baking and its eurythmy review; then zoom/drag-reorder.
4. **Preset manager:** redo the MUTATE sheet on the declared grid, pass the eurythmy gate, show the owner, then merge `claude/project-thread-kovp30` into integration (owner's OK) and do the `Editor.cpp` hook-up.
5. **Arp:** get the owner's OK on rev 4 layout, add the engine to the repo with tests, build the pattern library, GUI through the eurythmy gate, land after the preset manager.
6. **CPU last:** finish porting the LFO-modifier line from `wip/cloud-2026-12-06`, then cuts 4/7/8 and worker threads onto integration, each bit-exact against the oracle. Then PC timings when the PC is free.
7. **Factory presets:** keep the WIP bank editable; musical-usefulness audit, then one combined listening file with numbered timestamps.
8. Later: the broad plugin audit, then Linux and Mac builds.

### Cloud build tips (from earlier threads)
- Linux GCC needs a scratch-copy workaround: change `Engine::Voice ... = {}` to `= Voice{}`; use a hash stub for `contentHash`; Linux builds have about 13 environment-only test failures as a baseline.
- Windows syntax check in the cloud: mingw `g++ -fno-char8_t`. GUI previews can run under wine + xvfb (`preview.exe --snapshot out.png 100 --theme NAME --demo`).
- CI artifacts cannot be downloaded from the cloud sandbox; the preset-manager workflow prints PNGs as base64 in the job log instead.
- Files on the PC are CRLF (Windows line endings); keep them that way.
