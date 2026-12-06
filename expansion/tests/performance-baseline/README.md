# performance_sound baseline

A frozen copy of the engine headers (everything `port/Core.h` includes).
`tests/PerformanceAudit.cpp` compiles it as `production_before` and requires the
live engine's oscillator, envelope and route state to match it exactly, so any
unintended engine change fails `performance_sound`.

Re-baseline after each approved engine change: copy the same headers from
`port/` again and say in the commit which approved change moved the baseline.
Backward compatibility is not required (phaos, 2026-12-06), so the baseline is
the current approved engine, not a historical one.

Baseline: integration/xsynth2000 at 3fb663b (2026-12-06), plus the approved BAND top-end fix (TableReader.h).
