# tablebake (work in progress)

Bakes USER wavetables for factory presets straight from preset recipes (forge spec syntax),
then renders each preset before/after with VCO1 switched to the USER table.

Build (mingw + wine, like the preset forge): compile tablebake.cpp with port/DocumentAssets.cpp
and port/FactoryAssets.cpp, -Iport -Iassets, -static -lbcrypt, 256 MB stack.
Run: tablebake OUTDIR tables-src.txt pad.txt tex.txt (the preset spec files).

Note: port/ParamNames.h loops k < DestinationCount (64) over DestinationParams (48 entries):
an out-of-bounds read that crashes the forge under mingw. Local fix: k < std::size(DestinationParams).
