#!/bin/bash
# Runner 4c: finish cut 5 checks after the 2026-12-05 pause (mode 2 check, locked audit 93, routes 94).
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/91-lfotime-runner-status.log; . work/timing-lock.sh; echo "runner 4c (resume) $(date)" >> $S
mv logs/92-check-2.log logs/92-check-2-partial-before-pause.log
mv logs/93-lfotime-vs-ctrl0.log logs/93-lfotime-vs-ctrl0-partial-before-pause.log; mv logs/93-lfotime-vs-ctrl0.csv logs/93-lfotime-vs-ctrl0-partial-before-pause.csv
build/Release/cpu_cut_routes.exe x 0 2 check > logs/92-check-2.log 2>&1; echo "CHECK2 EXIT $? exact $(grep -c ' exact ' logs/92-check-2.log) differ $(grep -vc ' exact ' logs/92-check-2.log)" >> $S
lock_on 93
build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-ctrl0.vst3 "build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3" logs/93-lfotime-vs-ctrl0.csv 3 > logs/93-lfotime-vs-ctrl0.log 2>&1; echo "AUDIT EXIT $?" >> $S
build/Release/cpu_cut_routes.exe logs/94-routes.csv 0.5 6 > logs/94-routes.log 2>&1; echo "ROUTES EXIT $?" >> $S
lock_off
echo "end $(date)" >> $S
