#!/bin/bash
# Replacement for runner 2 after build 83 ran out of compiler heap: retry the incremental build, then the remaining checks.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
CM="/c/Program Files/CMake/bin/cmake.exe"; CT="/c/Program Files/CMake/bin/ctest.exe"; S=logs/82-cuts-runner-status.log
for t in 1 2 3 4; do "$CM" --build build --config Release --parallel 1 > logs/83b-build-all-retry$t.log 2>&1; r=$?; echo "BUILD RETRY $t EXIT $r $(date)" >> $S; [ $r = 0 ] && break; sleep 120; done
[ $r = 0 ] || { echo "end $(date) BUILD FAILED" >> $S; exit 1; }
"$CT" --test-dir build -C Release --output-on-failure > logs/83c-ctest-all.log 2>&1; echo "CTEST EXIT $?" >> logs/83c-ctest-all.log; grep "tests passed" logs/83c-ctest-all.log >> $S
(cd source && build-dsp-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/83d-reference.log 2>&1; echo "REF EXIT $?" >> $S
for d in 6 2; do build/Release/cpu_cut_routes.exe x 0 $d check > logs/84-check-$d.log 2>&1; echo "CHECK$d EXIT $? exact $(grep -c ' exact ' logs/84-check-$d.log) differ $(grep -vc ' exact ' logs/84-check-$d.log)" >> $S; done
build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-551b.vst3 "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" logs/85-cuts-vs-prev.csv 3 > logs/85-cuts-vs-prev.log 2>&1; echo "AUDIT EXIT $?" >> $S
build/Release/cpu_cut_routes.exe logs/86-routes.csv 0.5 6 > logs/86-routes.log 2>&1; echo "ROUTES EXIT $?" >> $S
echo "end $(date)" >> $S
