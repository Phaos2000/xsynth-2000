#!/bin/bash
# Detached runner 8: after runner 7, time cut 4 alone (final source with cut 4 removed vs final). Restores source and rebuilds final at the end.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
CM="/c/Program Files/CMake/bin/cmake.exe"; DLL="build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3"
S=logs/103-iso4-runner-status.log; echo "wait $(date)" > $S; . work/timing-lock.sh
while ! grep -q "^end" logs/100-iso13-runner-status.log 2>/dev/null; do sleep 30; done
echo "start $(date)" >> $S
P=source/port; F=work/iso-final4; mkdir -p $F; cp $P/ExpandedEngine.h $F/
build_plugin(){ for t in 1 2 3; do "$CM" --build build --config Release --target Xsynth2000 --parallel 1 > "logs/$1-build-try$t.log" 2>&1 && { echo "BUILD $1 OK try $t" >> $S; return 0; }; echo "BUILD $1 FAIL try $t" >> $S; done; return 1; }
node work/revert-ctrl0-edit.js $P/ExpandedEngine.h >> $S 2>&1 && build_plugin 103a && { cp "$DLL" work/prev-candidate/xsynth2000-no-ctrl0.vst3
lock_on 104;  build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-no-ctrl0.vst3 work/prev-candidate/xsynth2000-final6.vst3 logs/104-final-vs-noctrl0.csv 3 > logs/104-final-vs-noctrl0.log 2>&1; echo "AUDIT 104 EXIT $?" >> $S; lock_off; }
cp $F/ExpandedEngine.h $P/
build_plugin 103b; cmp "$DLL" work/prev-candidate/xsynth2000-final6.vst3 && echo "RESTORED identical DLL" >> $S || echo "RESTORED (DLL bytes differ from saved final)" >> $S
lock_on 105; build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev work/prev-candidate/xsynth2000-551b.vst3 work/prev-candidate/xsynth2000-final6.vst3 logs/105-final-vs-551b.csv 3 > logs/105-final-vs-551b.log 2>&1; echo "AUDIT 105 EXIT $?" >> $S; lock_off
echo "end $(date)" >> $S
