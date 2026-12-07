# Consolidated validation

The authoritative validation branch is validation/xsynth-consolidated. The benchmark builds the exact workflow revision and the pinned production baseline a4d9301 on the same Windows runner. In addition to the original eight scenes, idle-16 configures the same polyphonic patch but sends no note events; both binaries must produce exactly zero PCM and stereo silence flags. This measures callbacks delivered to idle instances, not DAW suspension policy. The prior eight scenes, trial counts, audio tolerances, runner, timing and scheduling conditions remain unchanged.
# Windows native VST3 A/B

The validation workflow builds `Xsynth2000` in Release x64 from pinned
production and candidate commits in separate clean checkouts. It compiles
one host against the candidate's checked-in VST3 SDK, loads the two complete
plug-ins through their exported factories, and calls `IAudioProcessor::process`
in `kRealtime` and `kSample32` at 48 kHz with 128 frames per callback. No GUI,
external preset, USER WAV, or private research asset is loaded.

The main comparison sets `XSYNTH_WORKERS=0` for the candidate. A separate
process requests one candidate helper, which matches its default on a machine
with at least two physical cores. Production predates the helper code and stays
serial. A fresh component is activated for every arm and only one component is
active at a time. The host checks that the requested helper is an additional
thread at activation. The static four-note, eight-member unison scene meets the
parallel group criteria. A helper may remain idle in other scenes. Runner
priority and affinity are preserved. This is a shared hosted VM with its own
scheduler and hardware. Treat individual tail timings as observations of that
run. Callbacks are driven back to back without an audio device or inter-callback
sleep, so the run does not measure DAW or production system load.

Each scene runs eight pairs with AB/BA order alternating. The host sends the
same generated 266-parameter state to both plug-ins, reads back the shared
parameter bits, and sends deterministic note events and transport positions.
Dense matrix and LFO-target scenes each configure twelve routes. Cutoff ramp
uses two sample-offset automation points per callback. ARP is absent from the
production revision and lies outside this comparison.

Setup, component activation, 64 warm-up callbacks, teardown, PCM capture,
validation, and filesystem writes are outside the timed interval. Each arm then
times 512 callbacks. The per-callback interval is the wall time of `process`.
The arm's process counters cover kernel and user CPU time across all threads,
including any active helper and the host's per-block bookkeeping. Process CPU
time can be coarse on Windows. Also inspect the independent process cycle counter
and compare per-pair values under the same runner conditions. A lower callback
latency and a higher total process CPU can occur together with a helper.

`trials.csv` contains per-arm timings and thread counts. `callbacks.csv` contains
raw callback wall times. `pcm.csv` compares each channel at the IEEE float bit
level, preserving signed zero, from an independent untimed replay of the complete
576-block trace including note onset and warm-up. The 32-bit little-endian stereo
PCM files are interleaved at 48 kHz. The two active fold cases also report exact
bit mismatch counts and use a whole-plugin absolute sample limit of 1e-7.
The other scenes require bit equality. Build logs, Git revisions, DLL SHA-256,
runner metadata, and scheduling mode are recorded with the CSVs. A failure of a
PCM gate fails the job while retaining the timing and PCM evidence. The Linux
engine and the isolated fold oracle provide separate evidence for individual
changes. These native measurements compare the complete revisions.

## Callback diagnostics

A separate host build with `XSYNTH_CALLBACK_DIAGNOSTICS` defined runs `poly-32` and
`unison-4x8`. Use the same DLLs, arguments and worker settings as the clean host.
Give each diagnostic invocation its own output directory. It retains the original
PCM replay, warm-up, pair order and trial length.

`diagnostics.csv` records the calling process and thread IDs, QPC frequency in
ticks per second, and raw QPC timestamps immediately around each plug-in call.
The `thread_cycles` column brackets that interval with Windows thread-cycle
queries. Both queries include some host measurement overhead. An empty field
indicates unavailable data. Callback wall time falls back to the host steady
clock if its raw QPC interval is unavailable.

`activation-threads.csv` records the cycle delta across each 512-callback trial
for each newly observed thread ID between the preactivation and active snapshots.
A zero records no observed cycle increase. A missing delta records a failed cycle
query. There is no row when no new thread was observed. Use the process and
thread IDs with a scheduler trace in the same clock domain to identify off-CPU
intervals. Thread cycles alone cannot establish elapsed off-CPU time. Use clean
host trials for acceptance figures.

Configure this host with the CMake option `-DXSYNTH_CALLBACK_DIAGNOSTICS=ON` to build both the instrumented host and `xsynth_scheduler_trace`. For a diagnostic pass, run `xsynth_scheduler_trace capture TRACE.etl HOST.exe BASELINE_DLL CANDIDATE_DLL OUTPUT_DIR CANDIDATE_HELPERS` with a fresh trace path and the full path to the host. Set `XSYNTH_WORKERS` to the same helper count. After the process exits, run `xsynth_scheduler_trace correlate TRACE.etl OUTPUT_DIR/diagnostics.csv OUTPUT_DIR/scheduler.csv`. Keep the capture sidecar beside the ETL through correlation. Keep the machine-wide trace private.

A valid scheduled interval means Windows reported the callback thread as current. It can include interrupt service or time unavailable to the guest. The descheduled interval sums the time between matching switch-out and switch-in events. The correlator leaves durations blank if it cannot establish coverage.
