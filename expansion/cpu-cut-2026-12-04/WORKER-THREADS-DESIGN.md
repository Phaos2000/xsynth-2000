# Xsynth 2000 worker threads: design (2026-12-05, candidate only, nothing applied)

## What threads can and cannot do
Threads spread the per-note work across cores. They lower the load on the busiest core (what a host's per-core meter shows) but raise total CPU. Measured upper limit on this machine (AMD Ryzen 5 PRO 5650U, 6 cores, 15 W laptop chip), worst-case patch, 32 members (`EXPERIMENTS.md` section 11, `logs\68b-thread-ceiling.log`):

| Layout | Busiest core, % of real time |
|---|---|
| Today: one engine, one thread | 26.6% |
| 2 threads, notes split | 17.8% |
| 4 threads, notes split | 14.7% |
| One note alone (perfect 4x would land here) | 7.6% |

The notes are balanced; 4 threads only reach 2.1x because this chip lowers its clock and shares its cache when 4 cores are busy. A desktop chip would scale closer to 4x. With unison 8 and 32 members there are at most 4 notes, so at most 4 useful threads. Threads alone cannot reach 5% at the worst case on this machine; with modulation every 8 samples the busiest core would be about 13%.

## What couples the notes today (from `source\port\ExpandedEngine.h`, `next()` around line 1335)
Per sample, `next()` runs: a global prefix (prepare, distortion control advance, `refreshLfoModifierFeedback`, the 4 LFOs, beat, `selectSharedNotes`, `advanceWidth`), then every member's `renderVoice`, then a global suffix (group normalise and fades, pool trimming, `renderTopologyTransition`, smooth-steal retirements, distortion control finish, gain, limiter).
- Members read only global values computed in the prefix (LFO values, beat, pan, state) plus their own note group. They write only their own voice and group, plus the shared `numericalFaults` counter.
- `refreshLfoModifierFeedback` averages every member's LFO-modifier outputs into the next sample's LFOs. Only active when a matrix route targets an LFO modifier (or its feedback is still decaying). This is the one true per-sample coupling between notes.
- `renderTopologyTransition` and smooth-steal retirements read every member's output of the same sample. They run only during a topology switch or a voice steal, for a short fade.
- `random()` is only used at note-on, outside rendering.

## Design
1. Sub-blocks. The processor already splits the host block at events. Each event-free span is cut into sub-blocks of at most 64 samples.
2. Serial prefix for the whole sub-block, on the host's audio thread: for each sample k compute and store the prefix values (LFO values, LFO value 0, beat, pan left/right, the stereo flag, distortion control state, topology tail positions). Voices then read `prefix[k]` instead of the engine fields. `selectSharedNotes` moves into the per-group work if it only reads that group's members; otherwise its result is stored per sample too.
3. Parallel part: whole note groups are dealt to workers (the host thread takes a share too). A worker renders its groups for all k samples, including the group's normalise, fade and clear steps, and writes per-group output buffers `[group][k]` (mono, left, right). Fault counts go to a per-worker counter summed afterwards.
4. Serial suffix per sample k: sum members without a group, then groups in ascending group order (the same order and the same float operations as today, so output is bit-identical), then pool trimming, retirements, distortion control finish, gain, limiter.
5. Fall back to today's per-sample serial path for the sub-block when: an LFO-modifier route is live or its feedback may still exist; a topology transition or smooth-steal retirement is running; fewer than 2 note groups are active; the patch is in the non-unison voice mode. The fallback is the existing code, unchanged.
6. Thread pool: created at `setupProcessing`/`setActive`, never in `process`. Workers join MMCSS "Pro Audio" (`AvSetMmThreadCharacteristics`), set flush-to-zero and denormals-are-zero like the audio thread, spin on an atomic generation counter for a short bounded time, then wait on `WaitOnAddress`. No allocation, locks or system calls on the audio path except the wake. Thread count: min(active groups, physical cores - 1, 3) workers plus the host thread. A parameter-free option, default off, so the shipped behaviour is unchanged until you decide.

## Risks
- Hosts that already spread tracks over cores (Renoise does) can have every core busy; extra threads then compete with other tracks and can make dropouts worse. Needs a real-host test before shipping.
- Sub-block overhead: two barriers per sub-block; at 64 samples that is about 1,500 barriers per second per instance.
- Bit-exactness must be proven: the threaded path is compared sample by sample against the serial path over the full route matrix (the `cpu_cut_routes check` harness) and the plugin parity tests.

## Prototype plan
Separate candidate in `work\threads-src` (copy of `source`) and `work\build-threads`; build option `XSYNTH_WORKER_THREADS`. Done when: bit-identical to serial on every route check and the parity tests; DSP gate and validator pass; paired timing against the main candidate in the same run (busiest-core and total CPU); a bundle in `work\build-threads`, uninstalled.
