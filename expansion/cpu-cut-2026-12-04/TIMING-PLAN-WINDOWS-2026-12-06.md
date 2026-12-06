# Windows timing plan for cut 6 and the sub-block worker threads (written 2026-12-06 in the cloud)

For the PC thread ("Finish Xsynth 2000 CPU cut") once the owner says the PC is free.
`<cpu-cut>` = this folder (`expansion/cpu-cut-2026-12-04`) in the PC tree. Use full paths
when running. House rules: take `BUILD.lock` for every build and every timing run, TEMP/TMP
inside `<cpu-cut>\tmp`, `--parallel 1` (+ `-m:1 -p:CL_MPCount=1`), `ctest --timeout 300`,
nothing else building or timing while a timing run is on.

## 0. Check the PC source matches what the cloud built on
The cloud work started from branch `wip/cloud-2026-12-06` (`expansion/port` = PC source with
cuts 1-5). Before copying any file, compare `<cpu-cut>\source\port\ExpandedEngine.h`,
`DualVcf.h`, `UnisonGroups.h`, `Plugin.cpp` with that branch's `expansion/port` (the PC copy may
have been edited since, e.g. by the audit batch). If they differ, apply the edits instead of
copying whole files: cut 6 with `work\apply-lfokind-edit.js` (unchanged), the threads with
`threads-subblock\threads-subblock.patch` (or `apply-subblock.py`, which needs python).

## 1. Cut 6 (extra-LFO shape/random kind memo)
Already proven bit-identical in the cloud (434 cases x distortion modes 6 and 2, hashes equal to
cuts 1-5). On the PC only the speed is left:
- Run runner 6 as planned: `bash work/run-lfokind-all2.sh` (applies the edit, builds, validator,
  ctest, DSP reference, route checks, then audit 98 `logs\98-lfokind-vs-lfotime.log` and routes 99).
- Keep cut 6 if the audit shows it not slower in any scene (expected: 0 to 2% faster, the
  discrete() lookups were 3 per extra LFO per sample). Revert from `work\ExpandedEngine.h.pre-lfokind` otherwise.
- Then runners 7 and 8 (cuts 1-3 and cut 4 timed alone), unchanged. Revert any cut that is not faster.

## 2. Worker threads, sub-block version
1. Fresh copy of `source` (with the kept cuts) to `work\threads-sb`. Copy in
   `threads-subblock\port\*` (or apply the patch, see step 0) and `cloud\CpuCutGolden.cpp`,
   `cloud\CpuThreadsTime.cpp` into `work\threads-sb\tests`. Add `threads-subblock\CMake-snippet.txt`.
2. Configure `work\build-threads-sb` with `-DXSYNTH_WORKER_THREADS=ON`; full build (runs the
   Steinberg validator; the first prototype hung there once: watch for a validator at 0% CPU).
   `ctest --timeout 300`. Expect `four_lfo_routing` etc. to pass (output is bit-identical).
3. Exactness on Windows/MSVC (the cloud proved it with GCC; this repeats it on the shipping compiler):
   `cpu_cut_golden 6 > g6.txt`, `cpu_cut_golden 2 > g2.txt` (serial build), then with
   `XSYNTH_WORKERS=1` and `XSYNTH_WORKERS=3`: `cpu_cut_golden_threads 6 > t6.txt` and mode 2.
   Every line (index, hash) must match; column 3 is the number of threaded samples
   (expected: 329 of 434 cases threaded, the rest are LFO-modifier/feedback routes that fall back).
4. Offline timing (locked): `cpu_threads_time 2 6 64 s,0,1,3`, the same with distortion 2, and
   with sub-block 32 and 16 for mode 6. Columns: serial, group-order on 1 thread, 2 threads,
   4 threads; busiest core and total CPU (all threads) in % of real time.
5. Plugin-level paired audit (locked): `cpu_cut_audit` main candidate DLL against the threads
   DLL, run three times: `XSYNTH_WORKERS=0` (threads build, serial: must equal the main DLL in
   output and time), `=1`, `=3`. The audit pins only the host thread; helpers float.
6. Report: the table below filled in, then the owner decides. A real-host test in Renoise
   (the owner's `cpu spike.xrns` project, CPU meter, any dropouts) comes before anything ships.

| Scene (32 members, distortion 6) | serial | 2 threads busiest (total) | 4 threads busiest (total) |
|---|---|---|---|
| worst case, no route | | | |
| LFO 1 -> VCO1 Pitch | | | |
| 12 routes (falls back, should equal serial) | | | |
| plugin audit: high-cpu one note / chord / song / worst | | | |

## What to expect (cloud figures, 4-core Xeon VM, see cloud/RESULTS-2026-12-06.md)
Busiest core falls by about 40% with 2 threads and about 45-50% with 4 threads; total CPU rises
about 20% (2 threads) and about 110% (4 threads), mostly helpers spinning between sub-blocks.
The 4-thread figure is limited by the costliest single note. The laptop chip (Ryzen 5 PRO 5650U)
lowers its clock with 4 cores busy, so expect less from 4 threads there.

## Tuning knobs if the PC numbers disappoint
- `GroupWorkers::SpinCycles` (200000 cycles, about 70 us): shorter spin = less total CPU, more
  wake-ups (each costs tens of microseconds on Windows).
- Sub-block length (`MaxBlock` 64 and the 64 in the plugin loop): longer = fewer hand-offs.
- Default helper count (`workerHelpers()`: physical cores - 1, at most 3). 1 helper may be the
  best trade on a DAW that already spreads tracks over cores.
