# tablebake (work in progress)

Bakes USER wavetables for factory presets straight from preset recipes (forge spec syntax),
then renders each preset before/after with VCO1 switched to the USER table.

Build with MinGW from the expansion directory (then use Wine on Linux).
The worktree must include the bounded DestinationParams lookup fix from integration
in ParamNames.h; the older unbounded lookup reads outside that array.

```sh
x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNOMINMAX -static -Iport -Iassets \
  tools/tablebake/tablebake.cpp port/DocumentAssets.cpp port/FactoryAssets.cpp \
  -Wl,--stack,268435456 -lbcrypt -o tablebake.exe
```

DocumentAssets.cpp includes the real morph payload definitions. Do not link
a second implementation of those functions.

Run: tablebake OUTDIR tables-src.txt pad.txt tex.txt (the preset spec files).
OUTDIR must already exist; use the real original preset specs. The three USER
table WAVs are the generated assets; listening.wav is the single audition file
with a numbered timestamp index in tables.txt. The report records unscaled
mid-channel RMS and stereo peak levels; both clips in each before/after pair use the same listening
gain, so a quieter replacement table is not hidden by independent normalization.

FREEZE aligns its frames to one another as before. The phase selector's KEEP/OFF
choices apply to continuous bakes, not the existing FREEZE algorithm; this is an
existing limitation, not a change to the baked phase behaviour.

Recipe validation is transactional per file: an unreadable, empty or malformed
file fails before the bake starts. Use `# comment` for comments and `#21 = n:0.25`
(or `B:#21 = n:0.25` for a MORPH overlay) for explicit parameter IDs. Normalized
values and wheel values must be finite in [0,1].

Parser regression (synthetic inputs and the public auxiliary recipe; no sound
rendering): use the build command above with `tools/tablebake/ParserTests.cpp`
in place of `tools/tablebake/tablebake.cpp`, then run the test executable with
an empty test directory and the path to `tools/tablebake/tables-src.txt`.
