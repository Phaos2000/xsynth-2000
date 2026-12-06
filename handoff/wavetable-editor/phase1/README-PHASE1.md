# Wave Programmer phase 1 (drop-in package)

Not yet on the PC. Install under BUILD.lock, after the 0a build passes.

## Files
- port/ProgrammerGrid.h (new): the 688x492 grid (u=4, 12 columns of 48, gutter 8, row 20, pitch 28), every control rect, plot mapping, DPI scaling with static_asserts.
- port/WaveProgrammer.h (rewritten): BROWSE / EDIT / IMPORT / BAKE tabs, theme roles only, cached DIB static layer, owner-drawn controls, drag and drop, two-press confirm instead of message boxes.
- port/WaveDraw.h (rewritten): EDIT tab on the grid; strokes apply when the stroke ends.
- port/WaveImport.h: lenient decode with notes; new table::encodeWave (float32 WAV with clm + srge chunks) for EXPORT.
- port/WaveAnalyze.h, port/WaveConvert.h (new): single cycle vs wavetable detection, layout alternatives, conversion.
- tests/ProgrammerTests.cpp (new, portable): 796 assertions pass (clang, Linux).
- tests/DrawUiTests.cpp, tests/WavetableUiTests.cpp: updated coordinates, DPI grid checks, import via CHOOSE FILE then IMPORT (sine -> 1 frame, clm 128 two-frame -> 2 frames). Both pass under wine (mingw build).
- tests/test_analyze.cpp, tests/test_convert.cpp: analyzer/converter unit tests (cloud harness form).
- shots/: GRAPHITE, STEEL, SAND renders of every tab; phase1-sheet.png overview.

## CMake (add next to the existing UI tests, inside the WIN32 block)
add_executable(xsynth_programmer_tests tests/ProgrammerTests.cpp port/DocumentAssets.cpp)
target_include_directories(xsynth_programmer_tests PRIVATE port)
add_test(NAME wave_programmer COMMAND xsynth_programmer_tests)
(link the same libraries as xsynth_wavetable_ui_tests, e.g. bcrypt). Add xsynth_programmer_tests to $gateTargets in validate-dsp.ps1.

## Disabled until phase 2
PITCH, PHASE, FRAMES selectors on IMPORT; AUDITION; RENAME.
