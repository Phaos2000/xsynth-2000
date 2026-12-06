#!/bin/bash
# Detached runner 6: waits for runner 5, applies the extra-LFO kind memo, rebuilds, checks exactness, times.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/96-lfokind-runner-status.log; echo "wait $(date)" > $S; . work/timing-lock.sh
while ! grep -q "^end" logs/95-threads-fix-runner-status.log; do sleep 30; done
mkdir -p work/prev-candidate; cp "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" work/prev-candidate/xsynth2000-lfotime.vst3
cp source/port/ExpandedEngine.h work/ExpandedEngine.h.pre-lfokind
node work/apply-lfokind-edit.js source/port/ExpandedEngine.h >> $S 2>&1 || { echo "APPLY FAILED" >> $S; echo "end $(date)" >> $S; exit 1; }
echo "start $(date)" >> $S
bash work/verify.sh 96
{ tail -1 logs/96a-dsp-gate.log; tail -1 logs/96b-build-all.log; grep "tests passed" logs/96c-ctest-all.log; } >> $S
(cd source && build-dsp-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/96d-reference.log 2>&1; echo "REF EXIT $?" >> $S
for d in 6 2; do build/Release/cpu_cut_routes.exe x 0 $d check > logs/97-check-$d.log 2>&1; echo "CHECK$d EXIT $? exact $(grep -c ' exact ' logs/97-check-$d.log) differ $(grep -vc ' exact ' logs/97-check-$d.log)" >> $S; done
lock_on 98; build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-lfotime.vst3 "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" logs/98-lfokind-vs-lfotime.csv 3 > logs/98-lfokind-vs-lfotime.log 2>&1; echo "AUDIT EXIT $?" >> $S
build/Release/cpu_cut_routes.exe logs/99-routes.csv 0.5 6 > logs/99-routes.log 2>&1; echo "ROUTES EXIT $?" >> $S; lock_off
echo "end $(date)" >> $S
