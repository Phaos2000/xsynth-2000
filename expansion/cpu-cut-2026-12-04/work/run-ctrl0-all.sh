#!/bin/bash
# Detached runner 3: waits for runner 2, applies the no-route control fast path, rebuilds, checks exactness, times.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/87-ctrl0-runner-status.log; echo "wait $(date)" > $S
while ! grep -q "^end" logs/82-cuts-runner-status.log; do sleep 30; done
mkdir -p work/prev-candidate; cp "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" work/prev-candidate/xsynth2000-cuts3.vst3
cp source/port/ExpandedEngine.h work/ExpandedEngine.h.pre-ctrl0
node work/apply-ctrl0-edit.js source/port/ExpandedEngine.h >> $S 2>&1 || { echo "APPLY FAILED" >> $S; echo "end $(date)" >> $S; exit 1; }
echo "start $(date)" >> $S
bash work/verify.sh 87
{ tail -1 logs/87a-dsp-gate.log; tail -1 logs/87b-build-all.log; grep "tests passed" logs/87c-ctest-all.log; } >> $S
(cd source && build-dsp-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/87d-reference.log 2>&1; echo "REF EXIT $?" >> $S
for d in 6 2; do build/Release/cpu_cut_routes.exe x 0 $d check > logs/88-check-$d.log 2>&1; echo "CHECK$d EXIT $? exact $(grep -c ' exact ' logs/88-check-$d.log) differ $(grep -vc ' exact ' logs/88-check-$d.log)" >> $S; done
build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-551b.vst3 "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" logs/89-ctrl0-vs-551b.csv 3 > logs/89-ctrl0-vs-551b.log 2>&1; echo "AUDIT EXIT $?" >> $S
build/Release/cpu_cut_routes.exe logs/90-routes.csv 0.5 6 > logs/90-routes.log 2>&1; echo "ROUTES EXIT $?" >> $S
echo "end $(date)" >> $S
