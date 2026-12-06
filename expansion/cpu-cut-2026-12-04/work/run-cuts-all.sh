#!/bin/bash
# Detached runner 2: waits for runner 1, then threads rebuild, main candidate build with band/mixed-band/LFO-feedback cuts, exactness checks, timing.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/82-cuts-runner-status.log; echo "wait $(date)" > $S
while ! grep -q "^end" logs/78-threads-runner-status.log; do sleep 30; done
echo "start $(date)" >> $S
bash work/verify-threads.sh 82
{ tail -1 logs/82a-dsp-gate.log; tail -1 logs/82b-build-all.log; grep "tests passed" logs/82c-ctest-all.log; } >> $S
(cd work/threads-src && ../build-threads-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/82d-threads-reference.log 2>&1; echo "THREADS REF EXIT $?" >> $S
bash work/verify.sh 83
{ tail -1 logs/83a-dsp-gate.log; tail -1 logs/83b-build-all.log; grep "tests passed" logs/83c-ctest-all.log; } >> $S
(cd source && build-dsp-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/83d-reference.log 2>&1; echo "REF EXIT $?" >> $S
for d in 6 2; do build/Release/cpu_cut_routes.exe x 0 $d check > logs/84-check-$d.log 2>&1; echo "CHECK$d EXIT $? exact $(grep -c ' exact ' logs/84-check-$d.log) differ $(grep -vc ' exact ' logs/84-check-$d.log)" >> $S; done
build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-551b.vst3 "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" logs/85-cuts-vs-prev.csv 3 > logs/85-cuts-vs-prev.log 2>&1; echo "AUDIT EXIT $?" >> $S
build/Release/cpu_cut_routes.exe logs/86-routes.csv 0.5 6 > logs/86-routes.log 2>&1; echo "ROUTES EXIT $?" >> $S
echo "end $(date)" >> $S
