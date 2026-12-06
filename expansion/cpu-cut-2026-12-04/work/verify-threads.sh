#!/bin/bash
# Verification of the worker-thread candidate (work/threads-src, XSYNTH_WORKER_THREADS=ON): DSP gate steps (validate-dsp.ps1 needs PowerShell 7, absent here, so its four steps run directly), full build (runs the Steinberg validator), native tests.
A="<cpu-cut>"
export TEMP="<cpu-cut>\tmp" TMP="<cpu-cut>\tmp"
CM="/c/Program Files/CMake/bin/cmake.exe"; CT="/c/Program Files/CMake/bin/ctest.exe"
P=$1
cd "$A/work/threads-src" || exit 1
{ "$CM" -S . -B ../build-threads-gate -G "Visual Studio 18 2026" -A x64 -DXSYNTH_WORKER_THREADS=ON "-DVST3_SDK_ROOT=<xsynth-root>/external/vst3sdk" -DXSYNTH_PLUGIN=OFF -DXSYNTH_DSP_HOST_TEST=ON && \
  "$CM" --build ../build-threads-gate --config Release --target xsynth_dsp_validation xsynth_reference_dsp_tests xsynth_tests xsynth_expansion_tests xsynth_identity_tests xsynth_legacy_tests xsynth_dssi_tests xsynth_pitch_tests xsynth_factory_tests --parallel 1 && \
  "$CT" --test-dir ../build-threads-gate -C Release --output-on-failure -E sound_validation && \
  ../build-threads-gate/Release/xsynth_dsp_validation.exe tests/reference-audio; echo "GATE EXIT $?"; } > "$A/logs/${P}a-dsp-gate.log" 2>&1
cd "$A"
"$CM" --build work/build-threads --config Release --parallel 1 > "logs/${P}b-build-all.log" 2>&1; echo "BUILD EXIT $?" >> "logs/${P}b-build-all.log"
"$CT" --test-dir work/build-threads -C Release --output-on-failure > "logs/${P}c-ctest-all.log" 2>&1; echo "CTEST EXIT $?" >> "logs/${P}c-ctest-all.log"
