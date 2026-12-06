# Worker threads, sub-block version (candidate, 2026-12-06, cloud work)

Not applied to `expansion/port`. Everything is behind the build option
`XSYNTH_WORKER_THREADS` (default OFF); without it the engine and plugin compile
to the same code as before (checked: see "Checks").

## What changed against the first prototype (`../threads-candidate`)
The first prototype handed work to the helper threads once per sample
(48,000 hand-offs a second), so 2 threads barely paid off. This version hands
off once per sub-block of up to 64 samples:

1. Serial prefix for every sample of the sub-block, on the audio thread:
   distortion control, the 4 LFOs, beat, stereo width. What members read from
   it (LFO values, dual-filter transition counter, pan gains, stereo flag) is
   stored per sample in `blockFrames`.
2. Whole note groups go to worker shares (the audio thread is share 0). Each
   group renders all samples of the sub-block: its part of `selectSharedNotes`,
   the member loop and the group suffix of `next()`, unchanged, into per-sample
   group results. Members read the stored per-sample values through their
   `frame` index (0 = the serial path, which reads the engine fields as before).
3. Serial suffix per sample: groups summed in ascending order (same float
   operations, same order as `next()`), then gain and output.

The sub-block falls back to `next()` (one sample) whenever something couples
notes within a sample: LFO-modifier or LFO-feedback routes, topology switches,
smooth-steal fades, distortion mode/drive/mix ramps, voices outside their
group, a pending `prepare()`, fewer than 2 note groups. Every condition is
decided at the start of the sub-block and cannot change inside it without a
host event, and a sub-block never crosses a host event or a parameter point.

Plugin: `process()` renders event-free spans of up to 64 samples through
`engine.nextBlock()`. A parameter that the host interpolates every sample keeps
the span at 1 sample, exactly as the per-sample loop applies it.

## Files
- `port/` full files to drop into the PC source (they already contain cuts 1-6):
  `ExpandedEngine.h`, `DualVcf.h`, `Plugin.cpp`, `GroupRunner.h` (interface),
  `GroupWorkers.h` (Windows pool: MMCSS, WaitOnAddress; from the first
  prototype incl. its validator-hang fix), `PortableWorkers.h` (std::thread pool
  for offline checks on any OS).
- `threads-subblock.patch` the same as a diff against `expansion/port` (cuts 6-8).
- `EngineBlock.inc`, `PluginLoop.inc`, `PluginWorkers.inc`, `apply-subblock.py`
  the generator (python3 apply-subblock.py <port folder>).
- `CMake-snippet.txt` build option and the offline targets.
- Harnesses: `../cloud/CpuCutGolden.cpp` (exactness), `../cloud/CpuThreadsTime.cpp` (timing).

## Checks (cloud, Linux g++ 13 -O2, 2026-12-06)
See `../cloud/RESULTS-2026-12-06.md`.

## Integration line (2026-12-06, 22:40 UTC)
`port/` and `threads-subblock.patch` are now regenerated from the integration
engine (claude/project-thread-xdqoub 18dd07b: matrix line, MORPH, cuts 6-8).
`apply-subblock.py` is CRLF-safe and, when the plugin loop has the MORPH tick,
ends each span at the next tick (16 samples) and runs the tick first.
Checks (cloud, g++ 13): CpuCutGoldenInteg 476 cases at drive 0/2/6 identical to
serial with 1 and 3 helpers; ThreadSanitizer clean (3 helpers, shard 1/40).
Timing at max unison (drive 6), busiest core: serial 16-18% -> 2 threads
10-11% -> 4 threads 8-11%; 12 mixed routes still fall back (22.7%).
