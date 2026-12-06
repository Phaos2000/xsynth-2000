#!/bin/bash
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/91-lfotime-runner-status.log; . work/timing-lock.sh; echo "runner 4b (lock-aware) $(date)" >> $S
while ps -ef | grep -v grep | grep -q "verify.sh 91"; do sleep 30; done
{ tail -1 logs/91a-dsp-gate.log; tail -1 logs/91b-build-all.log; grep "tests passed" logs/91c-ctest-all.log; } >> $S
(cd source && build-dsp-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/91d-reference.log 2>&1; echo "REF EXIT $?" >> $S
for d in 6 2; do build/Release/cpu_cut_routes.exe x 0 $d check > logs/92-check-$d.log 2>&1; echo "CHECK$d EXIT $? exact $(grep -c ' exact ' logs/92-check-$d.log) differ $(grep -vc ' exact ' logs/92-check-$d.log)" >> $S; done
lock_on 93
build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-ctrl0.vst3 "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" logs/93-lfotime-vs-ctrl0.csv 3 > logs/93-lfotime-vs-ctrl0.log 2>&1; echo "AUDIT EXIT $?" >> $S
build/Release/cpu_cut_routes.exe logs/94-routes.csv 0.5 6 > logs/94-routes.log 2>&1; echo "ROUTES EXIT $?" >> $S
lock_off
echo "end $(date)" >> $S
