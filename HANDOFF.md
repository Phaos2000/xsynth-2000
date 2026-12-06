# Xsynth 2000: MASTER handoff for the next AI assistant

FINAL version, 2026-12-06 about 23:25 UTC. All work was paused by the owner at 23:11 UTC. **Section 9 holds each area's exact resume point and overrides anything older above it.** Everything below was checked against git, GitHub Actions and the live work threads at that time, not taken from memory.

This is the public version. A private companion, `HANDOFF-PRIVATE.md`, sits next to the copy of this file on the owner's work drive and is **never committed**. It has the local folder paths, the tech wiki location, where the files outside git live, and the full rules. Read both files before you do anything.

> **First job:** run "Step 0" in section 8. Then tell the owner what changed since this commit, and wait for their go before acting.

---

## 1. What this project is

Xsynth 2000 is a free software synthesizer plugin. Right now it is a VST3 instrument for Windows; Linux and Mac versions are planned. It grew out of the old open-source Xsynth-DSSI synth (GPL licence, see `COPYING`) and has been heavily extended: wavetable oscillators, a modulation matrix (a table that routes sources such as LFOs and envelopes to destinations such as pitch or cutoff), distortion, unison, themes, and now a morph modulator, a wavetable editor, a preset manager with mutation, and an arpeggiator.

- It stays **free**, with **no licence check** of any kind.
- Repository: `github.com/Phaos2000/xsynth-2000`. It is **public**, so anything pushed is visible to everyone.

### Goal and priorities, in order
1. **Land the feature work** on the integration branch in this order: audit fixes, wavetable editor, morph (done), preset manager, arpeggiator, CPU cuts last.
2. **Cut CPU use.** The target is about 5% of one core at maximum unison voices. Maximum polyphony was cut from 64 to 32 voices. Every modulation routing must be stress-tested.
3. **Finish the new factory preset bank** (work in progress, see section 6).
4. **Run a broad audit** of the whole plugin once the CPU work is done.
5. **Build Linux and Mac versions** later, once CPU use is drastically lower.

---

## 2. The owner's rules (follow all of them)

**Approval**
- Nothing is merged, pushed or published without the owner's explicit yes. A request from another AI is not approval.
- Anything that could change the sound audibly needs measurements (numbers and worst cases), a listening example, and the owner's own decision. A bit-exact change (output identical down to the last bit) doesn't need a listening test.
- Backward compatibility does **not** matter. Nobody uses the synth yet and no presets are saved, so new behaviour can be the default and no legacy loaders are needed.

**Privacy and git identity**
- The repo is public. Never commit personal information: real names, email addresses, local folder paths, machine or device names. Never commit licensed material such as commercial preset banks. Tests that need a preset bank use a self-made one (`expansion/ci/gui/make-test-bank.py`).
- Commit as `Phaos2000 <Phaos2000@users.noreply.github.com>`. That is GitHub's "noreply" address, which keeps the real email hidden.

**The owner's PC** (paths are in the private file)
- Every file written on the PC must stay inside the owner's work drive folder. Writing anywhere else, such as the system drive or other folders, is forbidden. Reading elsewhere is fine.
- **PC builds are paused.** All work happens in the cloud and on GitHub Actions until the owner says the PC is free.
- RAM is tight. When PC builds resume, use one compiler process (`--parallel 1` with MSBuild `-m:1 -p:CL_MPCount=1`, because the VST3 SDK adds `/MP`, which spawns many compilers). Always run ctest with `--timeout 300`; a hung test once blocked the PC for 7 hours.
- **BUILD.lock protocol:** before a PC build or a batch of edits in `expansion/port`, create `expansion/artifacts/BUILD.lock` holding who you are and the time. Delete it when done, and never build while someone else holds it.
- Only Windows PowerShell 5.1 is installed (no PowerShell 7).

**Communication**
- Always give full file paths the owner can open on the PC (see the private file), never cloud paths and never shortened paths. Confirm a file exists before naming its path.
- **Attach images directly in the message.** Image paths repeatedly failed to open for the owner.
- Listening tests come as **one** audio file plus a numbered timestamp list, never as many files.
- For anything that needs the owner's review or decision, post the actual content and the options with your recommendation. Never post just a pointer to a file or to "section N". If an item stays open for a while, remind the owner.
- Explain technical terms in plain language the first time they come up.
- No idle work: when one thing waits, start the next useful task.
- Use cheaper models for routine work (lookups, status checks, file moves) and the strongest model for real work (DSP, code, design, audits). Keep chatter and polling lean.
- The owner expects close monitoring. Verify claims with raw evidence (git, CI logs) instead of relaying "it's running".
- Always say "Xsynth 2000", never the older Xsynth.

**GUI rules (very important to the owner)**
- Every GUI design or mockup follows the grid and **eurythmy** rules in the owner's tech wiki. Eurythmy means visual rhythm and order: one declared grid, like things look alike, edges align across groups, things are grouped by function, and every exception is declared. The wiki location is in the private file; read its `skill/SKILL.md` first, then the two design files named there, plus `expansion/docs/GUI-GRID-RULES.md` where present.
- **EURYTHMY GATE:** no GUI render reaches the owner until an independent reviewer has audited it and every violation is fixed. The reviewer must be a separate strong-model agent that has read those wiki files and is given the code, not your conclusions. The owner's words: "EVERYTHING NEEDS TO HAVE IT".
- Every right-click menu must be discoverable and fully themed. Discoverable means a visible cue: the small ≡ icon next to module labels, tinted in the accent colour when a sound option is off its default. Themed means it uses the theme's colours, fonts and grid, never a plain OS popup. The shared code is `expansion/port/ThemedMenu.h` and `ModuleMenus.h`.
- No new controls on the main panel, because there is no room. Name limits: presets 24 characters (and the name must fit the header field), wavetables 16.
- Mockups use the real font (Tahoma 10, 10 bold and 11, not anti-aliased). Render them natively at both 1x and 2x and never downscale.
- The default theme is GRAPHITE.

**Sound, timing and naming**
- **Timing must always stick to the grid.** Factory arp loops are whole beats (triplet rates use 12 steps) with no random nudges. A permanent test checks this.
- **Naming rule:** the owner is a poet. Arp pattern names describe only what the pattern does (its structure or motion) and never suggest a use, genre, instrument or image. Arp categories go by motion, and tags by technique. Ask the owner before applying the same rule to preset names.
- **Preset aesthetic:** every factory preset fits 90s IDM (Aphex Twin style), ambient techno (B12, Nuron, Stasis), electro (Carl A. Finlow style) or 90s underground and Detroit-style techno (Jeff Mills style). Nothing generic. Plenty of leads, plucks, basses, keys and arps alongside evolving pads and sci-fi sounds. Reese basses yes, kalimba no. Use the full effects range where it fits, tempo-sync anything rhythmic, and use original names.
- Aliasing (gritty digital artefacts) is liked, so the clean pitch limit is an opt-in right-click switch that is off by default.

---

## 3. Architecture and key files

All synth code lives under `expansion/`. The old C files `expansion/*.c` are the original Xsynth-DSSI and are reference only.

| Area | Key files |
|---|---|
| Build | `expansion/CMakeLists.txt` (CMake project `Xsynth2000`; tests are listed in a foreach loop), `expansion/build.ps1` (PC full build plus the DSP gate), `expansion/validate-dsp.ps1` |
| Plugin shell (VST3) | `expansion/port/Plugin.cpp`. The audio callback decodes MIDI events with their sample offsets and calls the engine. The arp sits between event decode and `engine.note()`. |
| DSP engine | `expansion/port/ExpandedEngine.h` (voices, oscillators, filters, envelopes, LFOs, mod matrix), `ExpansionParameters.h` (all parameter ids; new ids are appended at the end), `DualVcf.h`, `Distortion.h`, `DistortionEngine.h`, `Core.h` |
| Presets and state | `expansion/port/DocumentState.h` (preset encode and decode), `EditorData.h` and `DocumentAssets.h/.cpp`. The "EDT" container is a versioned chunk inside the preset that holds sub-chunks: `DRAW` (wavetable editor data), `MRPH` (morph), `META` (preset metadata) and, planned, `ARPS` (arp). |
| GUI | `expansion/port/Editor.cpp` (the whole editor, Win32 GDI), `Theme.h`, `ThemePreference.h`, `ThemedMenu.h`, `ModuleMenus.h`, `MorphUi.h` (morph tokens and declared exceptions) |
| Wavetable editor | `WaveProgrammer.h`, `WaveDraw.h`, `DrawFrame.h`, `DrawTools.h`, `WaveImport.h`, `WaveImportDialog.h`, `WaveResynth.h`, `WaveBake.h`, `TableOps.h` |
| Morph and mutation | `Morph.h`, `MorphBake.h`, `MorphUi.h`; `Mutate.h` (musical rules, locks, seeds), `MutateGuard.h` (test-renders candidates and rejects bad ones), `ParamNames.h` |
| Preset manager (branch only, see 4) | `PresetJson.h`, `PresetMeta.h`, `PresetLibrary.h`, `PresetDocument.h`, `PresetEditorHost.h`, `PresetEditorWin.h`, `PresetEditorBridge.h`, `PresetFactory.h`, `PresetFactoryWin.h`, `PresetBrowserLayout.h`, `PresetBrowserView.h`, `PresetPainter.h`, `PresetGdiPainter.h`, `BrowserWidgets.h`, `PresetMenus.h`, `PresetMutateSheet.h`, `tools/pack_factory_presets.py` |
| Arp (branch only, see 4) | `Arp.h` (engine), `ArpChords.h` (68 chords), tests `ArpTests.cpp` and `PatternTimingTests.cpp` |
| Tests | `expansion/tests/*.cpp`, run through ctest. Tests that need PC-only data carry the ctest label `pc-only`, and CI skips them. `tests/performance-baseline/` is a frozen copy of the engine for the `performance_sound` test; re-copy it after every approved engine change. |
| CI (GitHub Actions, Windows MSVC) | `.github/workflows/integration-windows.yml` (full build plus ctest), `gui-windows.yml` (GUI suites), and older `native.yml` and `au.yml`. Branches add their own, such as `preset-library-windows.yml` and `cpu-cut-windows.yml`. A newer push cancels the queued run, so "cancelled" runs are normal. |

**Parameter ids today** (always re-check `ExpansionParameters.h`): audit appendix 201-222, LFO2-4 matrix targets 223-234, MORPH 235-244, DriveExtension 245, LFO features 246-265, so `Count` is 266 on integration. The arp branch adds ArpSourceFirst 266, ArpFirst 278 and Count 300. LFO modifier destinations are 48-63 (DestinationCount 64).

**Engine size budget:** `sizeof(xs::Engine)` must stay under 768 KB. It is about 283 KB now.

**Docs in the repo:** `expansion/docs/` (`CURRENT-DEVELOPMENT.md`, `VALIDATION-CHECKPOINT.md`, `ROM-PROVENANCE.md`, `LFO-WHEEL-FIX.md`) and the many `expansion/*.md` notes (`AUDIT.md`, `DSP_VALIDATION.md`, `OPTIMIZATION_AUDIT.md`, `GUI_GEOMETRY_FROZEN.md`, `THEMES.md`, `FOUR_LFO_CHANGES.md` and more). The design docs that are not in git (arp, morph, wavetable editor, preset manager, mutation, audits, preset concepts) are on the owner's work drive; the private file lists them. Read those instead of re-deriving designs.

---

## 4. Branches, PRs and CI (checked 2026-12-06 about 22:25 UTC)

There are **no pull requests**, open or closed. Work lands by pushing to the integration branch, with the owner's OK.

"Ahead / behind" below means commits this branch has that integration lacks / commits integration has that this branch lacks.

| Branch | Tip | Ahead / behind | What it is |
|---|---|---|---|
| `integration/xsynth2000` | `2670329` | — | **The landing branch.** Everything finished lands here, and Windows MSVC CI runs on every push. |
| `claude/project-thread-kovp30` | `e8890c6` | 31 / 13 | **Preset manager**, with Editor.cpp hook-up, MUTATE live, save sheet and factory WIP bank. Not merged yet. Its last preset-tests run (`e44e1dc`) **failed**, and the run for `e8890c6` was queued at handoff. |
| `claude/project-thread-jp0ah3` | `39189ca` | 2 / 1 | **Arp**: engine, chord mode, host parameters and plugin hook-up (`1fde276`) on top of current integration. Full and GUI CI were running at handoff. Not merged yet. |
| `claude/project-thread-xdqoub` | `625eaed` | 0 / 3 | CPU thread. Its LFO-modifier merge has landed on integration; cuts 4, 7, 8 and worker threads are still being ported. |
| `claude/project-thread-jph5lh` | `678e28e` | 0 / 17 | Morph. Fully landed. |
| `claude/project-thread-xoq78w` | `75cdbdc` | 0 / 66 | Audit. Fully landed; the audit thread pushes to integration directly. |
| `claude/project-thread-j9klnv` | `30fb671` | 9 / 78 | Wavetable editor, old base. Its work landed on integration directly, so this branch is history. |
| `claude/project-thread-0i2fwr` | `592d16d` | 4 / 78 | Theme and GUI CI (GRAPHITE). Done; its CI landed. |
| `wip/cloud-2026-12-06` | `929c08e` | 0 / 76 | Old diverged CPU working copy. Its features are now on integration. Don't base work on it. |
| `native-ci` | `a90fef3` | 0 / 56 | Older Linux/native build CI experiment. |
| `main` | `e8ae42a` | 0 / 76 | Public release line (v0.1.3 era). Nothing has been merged into it. |
| `handoff/2026-12-06` | this commit | HANDOFF.md only | This file. |

**CI on integration:** the runs for the newest commit `2670329` were queued at handoff. The last green runs were the full build at `678e28e` (run 47706780039) and the GUI suite at `8def57c` (run 47707104614). **Check the `2670329` results first.**

---

## 5. State of each workstream

Each area was run by its own AI work thread. All of them stop with this handoff.

### 5.1 Audit (filters, distortion, envelopes, oscillators)
- **Landed on integration:**
  - the audit batch and safe voice end
  - a 5 Hz DC blocker on the output (removes the constant offset that narrow pulse waves put on the signal)
  - XOR follows VCO levels
  - opt-in clean pitch limit (VCO right-click, off by default)
  - LFO rate 0.01-100 Hz
  - LFO2-4 rate, phase and polarity as matrix targets
  - a sync fix for multi-cycle tables
  - CLEAN fractional hard sync (the slave restarts between samples, about 10 dB less aliasing)
  - CLEAN stays clean under XMOD phase modulation (`2732edd`)
  - BAND wavetables keep their top end
  - VCF B follow is now Off or Env+LFO
  - the mod wheel no longer closes the filter by itself
  - themed menus and ModuleMenus
  - `pc-only` ctest labels
  - `performance_sound` re-baselined to the merged engine (`625eaed`)
- **In progress, approved:** "EXP envelopes follow sustain modulation after the decay". It is being built and is **not yet on integration**.
- **Needs the PC:** `sound_validation` with the full reference data, and speed timings.
- **Later cleanup:** delete the legacy cutoff and drive-law code once the new factory bank exists.

### 5.2 Wavetable editor
- **Landed on integration:** the EDT container and phases 1-3e. That covers the wave programmer, recording-to-wavetable import, patch bake with capture points, A>B keyframes with per-parameter curves, edit tools, transforms, a harmonics view, table operations, COMPARE, keyframes from presets, sounds and WAV recordings, IMPORT NOISE (the noise between a recording's harmonics as its own table), FREEZE bake and ADAPTIVE FRAMES.
- **In progress:** baking tables into the WIP presets, and the eurythmy gate on every editor tab.
- **Open:** zoom, drag-reorder, processing morph, and a preset picker for keyframes that uses the preset manager.

### 5.3 Morph modulator (snapshot morph A>B>C>D plus VECTOR XY, like a Nord-style morph)
- **Landed** with the MORPH page, the MRPH chunk, BAKE TABLE sweep and the HOLD A hint. Its page **passed the eurythmy gate** (`678e28e`). The mutation engine (`Mutate.h`, `MutateGuard.h`) is on integration as well.
- **On hold:** true per-voice morph of matrix destinations, because it collides with the CPU work in the voice loop.
- Note: HOLD A ignores switch-type parameters such as filter type or distortion mode, by design. Set modes in snapshot A and morph the amounts.

### 5.4 Preset manager (tags, authorship, browser, mutation)
- **Design approved:** an overlay browser, an embedded factory bank, a user library in `Documents\Xsynth 2000\Presets`, a hidden Legacy pack, category and tag lists, no ratings, an author field, custom tags, and the factory WIP pack copied to `Documents\Xsynth 2000\Presets\Factory (WIP)` so it stays editable until the owner commits it.
- **On integration:** themed menus and preset headers (`de72073`).
- **On branch `claude/project-thread-kovp30` only:** META, the library, the browser, the save sheet, the factory pack, the Editor.cpp hook-up (`af17e34`), and MUTATE live in the editor (`0d219ef`: generate on a worker thread, audition, UNDO, KEEP into the patch or into MORPH B).
- **Rejected by the owner:** the first MUTATE sheet, for "bad use of space". It was redone on a shared 9-column grid and has gone through two eurythmy reviews. **The owner hasn't seen the redo yet.** It must pass the gate before they do.
- **Broken:** the preset-tests CI failed on `e44e1dc`; the `e8890c6` result was pending.
- Shared sheet grid (in `PresetBrowserLayout.h`): 624 px wide, 9 columns of 64 px on a 68 px pitch. Column 0 holds the labels; buttons are 2 columns wide with the primary one on the right; groups sit 8 px apart inside and 16 px apart between. The owner's rule keeps the save NAME field at 195 px, the same as the header field.

### 5.5 Arpeggiator (third tab MATRIX | MORPH | ARP)
- **Design rev 7 passed 4 eurythmy audits.** The panel shows a compact status strip (step lights, pattern name, on/off, latch, rate, octaves). All per-step editing happens in an EDIT overlay; there are no pages and no duplicate editors.
- **Engine passes 107k checks and a fuzz run.** It has 16 steps, polymeter lanes, MOD A/B with step-to-MORPH, player conditions, accent, slide, nudge, scale lock (15 scales), ratchets up to 8 with velocity ramp and pitch climb, slots A-D, and patterns that store their play settings.
- **Pattern library v1:** 156 patterns with neutral, behaviour-only names. A permanent grid-timing test runs 563k notes with 0 off the grid. A listening file has been sent; **the owner's keep/cut feedback is pending.**
- **Chord mode:** 68 chords plus LEARN with 8 user slots, one chord per pattern (approved). It is built in `Arp.h`. User chords still need saving in the ARPS chunk.
- **On branch `claude/project-thread-jp0ah3`:** engine, chords, host parameters and the Plugin hook-up. **Still to do:** the ExpandedEngine hook-up, the ARP tab GUI in Editor.cpp, the pattern browser (reuse `BrowserWidgets.h`), the ARPS save chunk, and landing.

### 5.6 CPU cuts
- **Landed:** the installed-build features that integration was missing: LFO delay, fade, skew and start phase; run modes; 16 LFO-modifier destinations; DriveExtension; the 32-voice cap; tail stop; and the PWM moving pulse. The engine shrank from 779 KB to 283 KB.
- **Being ported bit-exact:** cuts 4, 7 and 8, plus the optional worker-thread mode (2 threads on 64-sample sub-blocks, which cuts the busiest core about 40%). An exactness oracle hashes 380 render cases before and after each change. Cuts 1 and 2 were reverted because they were slower.
- **Honest status:** the 5% target is not reachable bit-exact. "Middle B", a cheaper but not bit-exact modulation option, is **parked OFF**. The owner skipped its listening test, so don't ask about it.
- **Needs the PC:** Windows timings.

### 5.7 Theme
- Done. GRAPHITE is the default and the Windows GUI CI passes.

---

## 6. Factory presets (work in progress)
- 71 presets were built with a "forge" tool that renders text recipes on the real engine. The owner's feedback has been applied to pads 1-8; the owner will tune the rest personally.
- The bank is **WIP and everything stays editable**. Nothing is frozen into the factory set until the owner says "commit".
- Lessons learned:
  - Every polyphonic preset must set Voices high, because unison eats the default.
  - Narrow pulse widths used to cause DC offset; the new DC blocker handles that.
  - Morph amounts, not modes (see 5.3).
- Concepts, recipes and listening files are on the owner's work drive (see the private file).

---

## 7. MASTER TO-DO LIST (priority order)

### A. Fix and verify first
1. **CI on integration `2670329`:** read the full build and GUI results, fix any failure, and get both green.
2. **Preset manager CI:** the failure at `e44e1dc`. Check `e8890c6`; if it's still red, read the job log and fix it.
3. **Arp branch CI** (`39189ca`): check the full and GUI runs.
4. **Re-copy `tests/performance-baseline/`** and regenerate the WaveSharingReference fixture (generated from `port` with the CPU thread's `genfix.py`) after every approved engine change.
5. **Placeholder factory presets** (`tools/MakePlaceholderPresets.cpp`): regenerate whenever the parameter Count changes. It went 245 → 266 → 300 with the arp.

### B. Finish what's half done (in landing order)
6. **Audit:** land "EXP envelopes follow sustain mod after decay" (approved) with tests, then re-baseline the performance lock.
7. **Wavetable:** bake tables into the WIP presets, then pass the eurythmy gate on all tabs and show the owner. After that: zoom, drag-reorder, processing morph, and the keyframe preset picker.
8. **Preset manager:** finish the MUTATE sheet redo through the gate and show it to the owner with images attached. Get CI green. With the owner's yes, merge `claude/project-thread-kovp30` into integration.
9. **Arp:**
   - Get the owner's keep/cut list for the 156 patterns.
   - Save user chords and patterns in the ARPS chunk.
   - Hook up ExpandedEngine.
   - Build the ARP tab GUI and the EDIT overlay to the rev 7 geometry, using ThemedMenu and BrowserWidgets.
   - Pass the eurythmy gate.
   - Keep the timing test green.
   - Land after the preset manager, with the owner's yes.
10. **CPU, last:** port cuts 4, 7 and 8 and the worker threads onto integration, each bit-exact against the oracle. Make 2 threads the default if the owner agrees.

### C. Owner decisions still open
11. The arp pattern keep/cut list, and later a per-step chord row.
12. Whether the naming rule (behaviour-only names) applies to preset names too.
13. Committing the factory bank. It stays WIP until they say so.
14. The worker-thread default (2 threads recommended).
15. Wavetable design leftovers: default cycle length, lighter mipmaps (a quality rule applies) and resynthesis options.

### D. Needs the PC (when the owner frees it)
16. A full PC build with `build.ps1` under BUILD.lock (one compiler, ctest `--timeout 300`).
17. `sound_validation` with the full reference data, and the tests labelled `pc-only`.
18. Windows CPU timings for every cut and for the threads, measured against the 5% target.
19. A plugin check in a real host: GUI, presets, arp sync to the host tempo.

### E. Audit and verify later
20. **Broad plugin audit** (owner's roadmap item 1):
    - all DSP modules
    - every modulation routing stress-tested at 32 voices and maximum unison
    - preset save and load round-trips
    - denormals (tiny numbers that slow the CPU down) and NaNs (invalid numbers that break the audio)
    - thread safety
    - GUI eurythmy on every page
21. **Musical-usefulness audit of the factory bank**, then **one** combined listening file with a numbered timestamp list.
22. Delete the legacy cutoff and drive-law code once the new bank is final.
23. Per-voice morph, once the CPU work settles.

### F. Later
24. Linux and Mac builds. There is an old `native-ci` branch (a Linux shared-plugin experiment) and `au.yml` for Mac AU.
25. A release from `main`, with the owner's yes.

---

## 8. Commands

### Step 0: check what changed (do this first, report to the owner, then wait)
```bash
git clone https://github.com/Phaos2000/xsynth-2000 && cd xsynth-2000
git fetch origin '+refs/heads/*:refs/remotes/origin/*'
git log -1 --oneline origin/handoff/2026-12-06               # the handoff commit
git log --oneline 9f05c57..origin/integration/xsynth2000      # new on integration since handoff
git for-each-ref --sort=-committerdate refs/remotes --format='%(refname:short) %(objectname:short) %(committerdate:iso) %(subject)'
for b in $(git branch -r | grep -v HEAD); do echo "$b ahead/behind: $(git rev-list --left-right --count $b...origin/integration/xsynth2000)"; done
gh api 'repos/Phaos2000/xsynth-2000/pulls?state=all'
gh api 'repos/Phaos2000/xsynth-2000/actions/runs?per_page=30' --jq '.workflow_runs[]|"\(.name) | \(.head_branch) | \(.head_sha[0:7]) | \(.status) \(.conclusion)"'
```
Also look on the owner's work drive for design docs newer than this file. The private file lists the folders.

### Build and test (what CI runs, Windows MSVC)
```
cmake -S expansion -B build -A x64
cmake --build build --config Release --parallel 2 -- /p:CL_MPCount=1
python expansion/ci/gui/make-test-bank.py expansion/tests/dssi/banks/XsynthBank1
ctest --test-dir build -C Release -LE pc-only --output-on-failure --timeout 300
```
On the owner's PC, use `--parallel 1 -- -m:1 -p:CL_MPCount=1` and hold BUILD.lock.

### Reading a failed CI job
```
gh api repos/Phaos2000/xsynth-2000/actions/runs/<run_id>/jobs --jq '.jobs[]|"\(.id) \(.name) \(.conclusion)"'
gh api repos/Phaos2000/xsynth-2000/actions/jobs/<job_id>/logs | grep -nE 'error|Failed|\*\*\*' | head -100
```
CI artifact downloads may be blocked from cloud sandboxes. The preset workflow prints its PNG snapshots as base64 lines (`PNG64 <name> <data>`) in the job log instead.

### Cloud build tips
- Linux GCC needs a scratch-copy workaround: change `Engine::Voice ... = {}` to `= Voice{}`, and use a hash stub for `contentHash`. A Linux test run has about 13 environment-only failures as its baseline.
- For a Windows syntax check in the cloud, use mingw `g++ -fno-char8_t`. GUI previews run under wine plus xvfb: `preview.exe --snapshot out.png 200 --theme GRAPHITE --demo` (`--snapshot` must be the first argument). Interaction tests under wine need `LC_ALL=C.UTF-8` and the self-made bank.
- The PC's `assets/PreparedFactory.inc` differs from the repo copy.
- Files from the PC are CRLF (Windows line endings), and Editor.cpp is mixed. Keep the endings as they are; edit Python-generated files in binary mode.
- Integration moves fast: fetch and rebase right before every push.

---

## 9. FINAL resume points (all work paused 2026-12-06 23:11 UTC; overrides older lines above)

### 9.0 State at pause
- Integration head: **`9f05c57`**. Its GUI run (47714529141) **failed 1 of 6: `interactions`**. Its full build (47714529116) was still running at handoff. The runs for `6cc2d86`, `631807d` and `9b08b48` were cancelled by newer pushes, so nothing after `2670329` (full build green, GUI failed) is fully verified.
- **Approved and landed since the earlier handoff:** output DC blocker (5 Hz) and mixer DC blocker (the DC blocker is NOT open), EXP envelopes follow a routed Sustain (`c991740`), glide in octaves / log pitch in both engines (`9b08b48`), CLEAN under XMOD PM (`2732edd`), CPU cuts 3-8 with 1+2 reverted (`f424a09`, bit-identical, about 12% faster), Wave Programmer eurythmy pass (`631807d`, `9f05c57`).
- **Approved but NOT landed:** worker threads on by default with 2 threads (branch `claude/project-thread-xdqoub`); measuring the non-bit-exact CPU options (needs ONE listening file plus numbers before anything lands).
- Branches with unmerged work (ahead / behind integration): `claude/project-thread-kovp30` preset manager `86345bd` (34 / 24); `claude/project-thread-jp0ah3` arp `4da2bd6` (3 / 3); `claude/project-thread-xdqoub` CPU `427d3c4` (1 / 3); `claude/wavetable-tables-wip` `cf09871` (1 / 0). Everything else is fully merged or historical. No PRs exist.

### 9.1 FIRST, before any new work
1. Let Windows CI run to completion on the latest integration commit (full build and GUI) and fix what fails. Known failures:
   - `interactions` (GUI run on `9f05c57`).
   - `interactions` and `rom_matrix_menus`: "Destination Off must disable only its source and extension". This is a port bug from the matrix-line merge.
   - `candidate_tests`: build error, `PickerFixtures` needs `DestinationMenu.h`.
   - `plugin`: failing since before the matrix-line port; investigate.
   - Wavetable tests to watch: `wave_programmer`, `wavetable_ui`, `adaptive_frames`.
   - Known failures on integration's own GUI suite before the arp: `four_lfo_ui`, `editor`, `interactions`. Compare a branch against integration before blaming it.
2. Bug: `port/ParamNames.h` loops `k < DestinationCount` (64) over `DestinationParams`, which has only 48 entries. That out-of-bounds read crashes the forge tool under mingw. Fix it.

### 9.2 Audit: done; nothing half-done
- Rules: after any approved engine change, re-copy the changed `Core.h`-closure headers into `expansion/tests/performance-baseline/` (see its README). **Patches that only use default settings run the LEGACY engine (`Core.h`), so every DSP change must cover both engines.** The WaveSharingReference fixture comes from `expansion/cpu-cut-2026-12-04/integration/genfix.py`. Linux harness baseline: 13 environment-only failures.
- No decisions pending. Small open item: make VCF B Follow mode 2 (ENV+LFO+WHEEL) consistent now that the wheel no longer closes the filter. Possible next audit areas: voice stealing, and the CPU cost of the distortion modes.

### 9.3 Wavetable editor
- Done on integration: full eurythmy pass (layout record `expansion/docs/WAVE-PROGRAMMER-LAYOUT.md`), canvas text 12 px, readouts at x=130; the independent eurythmy gate was clean.
- Half-done on `claude/wavetable-tables-wip` (`cf09871`): `WaveBake.h` fix so FREEZE follows the MORPH SWEEP automation (frozen sweeps used to be flat), and `expansion/tools/tablebake` (bakes the preset USER tables and renders each preset before and after; forge parser plus bake calls, mingw + wine). Outputs are on the owner's work drive (see the private file).
- Next, in order:
  1. **Owner's request:** the "WAVE PROGRAMMER" title text is too small and wastes its row. Make the title itself bigger to fill the title row; the earlier change enlarged pane text, which was not what they meant. Then run the eurythmy gate again before showing it.
  2. Level-match the Aurora USER table (about 14 dB quieter than the ROM version).
  3. Rebake Ice Core with the FREEZE fix (it now sweeps, brightness 2.3 to 8.8). All 64 frames report "not settling" because the +7-semitone equal-tempered fifth beats; consider baking with VCO2 tuned to a pure 3:2.
  4. Give the preset recipes their tables (VCO1 Source = USER, Slot 0/1/2, Frame = MORPH/MORPH/STEP); tables travel as USER slots in EDT.
  5. Merge `claude/wavetable-tables-wip` with the owner's OK.
- Still open: zoom, drag-reorder, processing morph, keyframe preset picker.

### 9.4 Morph, mutation and factory presets: nothing in progress in code
- All on integration (`678e28e`). MORPH page passed 3 independent eurythmy audits; tokens and declared exceptions in `port/MorphUi.h`.
- Waiting on wavetable: baked USER tables for Aurora Tape Loop, Ice Core Sample 7, Nebula Index Pad (9.3).
- Waiting on the preset manager: MUTATE sheet hook-up and META in `encodePreset`. The 71 presets are still **text recipes**; export them to real preset files with META once the preset manager lands. The forge tool and recipes are saved on the owner's work drive.
- Next: the owner tunes the bank (WIP until they commit); export the recipes; hook mutation into the sheet, then derive category profiles from the factory set (mutation design section 5); re-check the mutation guard's DC rule now that the DC blocker has landed. Per-voice morph stays on hold.

### 9.5 Preset manager, MUTATE, module menus (branch `claude/project-thread-kovp30`, `86345bd`, not merged)
- Done on the branch: Editor.cpp hook-up (themed preset overlay on BROWSE/SAVE/arrows/name field, MUTATE live with KEEP into PATCH or MORPH B, embedded factory bank), eurythmy reviews 1-3 fixed, the Editor hosts the themed module menus (`ModuleMenus.h`, opened by right-click or the header ≡ icon), GUI tests updated.
- CI: preset tests green on `86345bd` (run 47712143795); GUI suite failed (47712143799) and the full build was cancelled. Both must be re-run and green.
- **Half-done: eurythmy review 4 FAILED with 15 findings, none fixed yet.** The findings:
  - greyed Paste items in module menus
  - sheets 2-4 px off-centre
  - one look used for three states
  - disabled button looks like an off chip
  - SORT should be a dropdown
  - right-click moves the selection off the preset being heard
  - KEPT readout in the wrong group
  - BASED ON gap
  - browser info pane / list column space
  - baseline drift at 200%
  - menu arrow edge
  - the ≡ cue relies on colour only
  - no keyboard traversal
  - % format
  
  The full list with fixes is in `RESUME-preset-manager.md` on the owner's work drive (see the private file).
- Next: fix review 4, re-review until PASS, only then show renders to the owner (images attached); re-run GUI + full build; merge into integration with the owner's OK.

### 9.6 Arpeggiator (branch `claude/project-thread-jp0ah3`, `4da2bd6`, not merged)
- Done: `Arp.h` with all first-build features; chord mode (one chord per pattern + 8 LEARN slots; `ArpChords.h` with 68 chords named by symbol, voicings, inversions, FIXED or SCALE mode). Tests: ArpTests 119,640 checks with 0 failures, ArpChordTests pass, PatternTimingTests finds 0 of 156 patterns off the grid. 156 neutral-named patterns; listening files; rev 7 mockups passed the eurythmy audit; `ARP-DESIGN.md` on the work drive. Full resume note `RESUME-ARP.md` on the owner's work drive.
- Half-done: plugin hook-up = arp commit `1fde276` merged with integration up to `6cc2d86`. Arp parameter ids 266..299 (Count 300). CI on `4da2bd6`: GUI failed (47712202979); full build (47712200832) still running at handoff. Fix only the failures the arp causes.
- Next: 1) CI and merge (owner's OK); 2) ARPS state chunk saving slots A-D and the 8 user chords; 3) editor ARP tab on the rev 7 geometry with CHORD, VOICE, INV, MODE fields and a LEARN button, through the eurythmy gate; 4) pattern browser (reuse `BrowserWidgets.h`); 5) measure CPU use in the plugin.
- Open with the owner: verdict on the rev 7 layout; which patterns to keep or cut; feedback on the chord list.

### 9.7 CPU (branch `claude/project-thread-xdqoub`, `427d3c4`, not merged)
- Done (on integration): matrix-line port (DriveExtension 245, LFO features 246-265, Count 266); cuts 3-8 in, 1+2 reverted; bit-identical on 476 golden cases x 3 drives; max unison went from 19.9% to 17.5% of a cloud core.
- Half-done: worker threads on by default with 2 threads (approved); the `XSYNTH_WORKERS` environment variable overrides. A real threaded check found 4 differing cases (LFO2-4 target routes); after a fallback fix all 476 x 3 cases are identical with 1 and 3 helpers. New ctest `worker_threads_exact`. **Earlier "threads identical" claims did not actually exercise the threads; only `427d3c4` is verified.** Still to run: Linux suite, TSan (ThreadSanitizer, a tool that detects data races between threads), Windows CI, then merge with the owner's OK.
- Next: fix the CI failures in 9.1; finish the threads check and merge; then measure the non-bit-exact options (approved to measure), fast fold sine first: error, worst cases, CPU saving, plus ONE listening file with a timestamp list. Nothing audible lands without the owner's OK. Middle B stays parked OFF. Helper scripts: `expansion/cpu-cut-2026-12-04/integration/tools`.

### 9.8 Theme: done (GRAPHITE default).
