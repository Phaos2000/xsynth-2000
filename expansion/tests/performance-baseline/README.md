# performance_sound baseline

A frozen copy of the engine headers (everything `port/Core.h` includes).
`tests/PerformanceAudit.cpp` compiles it as `production_before` and requires the
live engine's oscillator, envelope and route state to match it exactly, so any
unintended engine change fails `performance_sound`.

Re-baseline after each approved engine change: copy the same headers from
`port/` again and say in the commit which approved change moved the baseline.
Backward compatibility is not required (phaos, 2026-12-06), so the baseline is
the current approved engine, not a historical one.

Baseline: claude/project-thread-xdqoub (2026-12-06): integration/xsynth2000 at 8def57c plus the approved 2026-11-08 matrix line (LFO delay/fade/skew/start phase and run modes, 16 LFO modifier destinations, drive extension, unified Shape / Position destinations), the 32-voice cap and tail stopping.
