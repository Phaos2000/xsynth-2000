# Phase 3b: OSC / FILTER / AMP capture points for the bake

## capture-tap.patch (ExpandedEngine.h, written against the audit batch's version)
Adds a public `Engine::CaptureTap{osc,filter,amp}` and a `capture` pointer (null by default), and sums each voice's
oscillator mix, filter output and post-amp-envelope sample into it at the four voice render sites (scalar path and the
three SIMD batch paths). With the pointer null (the plugin), no arithmetic changes: the scalar path only splits
`networkSample(...)*env1` into two statements with the same float operations; cost is one predictable branch per voice
sample. Owner: the audit thread (ExpandedEngine.h). Apply after the audit batch lands.

## port/WaveBake.h, port/WaveProgrammer.h
`BakeOptions::capture` (OUTPUT, OSC, FILTER, AMP). Detects the tap at compile time, so the same files build with or
without the patch; without it only OUTPUT is offered. BAKE tab: CAPTURE selector (enabled only when the tap exists),
report names the capture point. Replaces the phase 3a copies.

## Tests (cloud)
- CaptureTapTests.cpp (8 checks, needs the patch): AMP capture matches OUTPUT on the init patch (correlation 1.000),
  a closed filter (cutoff .25, bright wave) makes FILTER ~140x darker than OSC, renders deterministic.
- BakeTests.cpp still passes without the patch (7 checks). Windows UI test passes with and without the patch.
