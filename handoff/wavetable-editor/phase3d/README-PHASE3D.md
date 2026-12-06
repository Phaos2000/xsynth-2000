# Phase 3d: grid pass, name limit, rest of phase 2 UI

Rules applied (tech wiki, eurythmy checklist): one declared grid (u=4, margin 12, gutter 8, 12 columns of 48), alignment across groups, like with like, integer coordinates.
New grid rule: every control edge sits on an even column boundary (cells of 2 or 4 columns, never 3), so edges line up from row to row on every tab.

- BROWSE: SAMPLE(0,4) FRAME(4,4) SLOT "USER n"(8,2) COPY TO USER(10,2)
- EDIT: FRAMES(0,4) POINTS(4,4) UNDO(8,2) REDO(10,2)
- BAKE tools: NOTE TIME FRAMES DC LEVEL PHASE, 2 columns each; Command1: CAPTURE(0,4) MODE(4,4) SET A(8,2) SET B(10,2); Command2: BAKE(0,4) CANCEL(4,4) STORE(8,4)
- IMPORT recording row: AS A RECORDING / AVERAGE: n CYCLES / REGION, plus the overview band with draggable start/end markers; label "REGION a - b S"; status hint "DRAG THE REGION MARKERS TO CHOOSE THE PART".

Wavetable names: max 16 characters (UTF-8 aware, trailing spaces trimmed), for imported, baked and A>B tables.

Files: port/WaveProgrammer.h, tests/WavetableUiTests.cpp, tests/DrawUiTests.cpp. WaveResynth.h unchanged from phase 2.
Tests (mingw + wine): WavetableUiTests pass, DrawUiTests pass, ProgrammerShots pass in GRAPHITE/STEEL/SAND.
