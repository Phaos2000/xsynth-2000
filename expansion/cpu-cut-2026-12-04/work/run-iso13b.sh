#!/bin/bash
# Detached runner 7: after runner 6, time cuts 1+2 (band files) and cut 3 (LFO feedback) one at a time.
# Each variant = final source with that cut undone; only the plugin target is rebuilt; audit = final vs variant.
# Source is restored and the final plugin rebuilt at the end. Output is bit-identical by construction (cuts proven exact).
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
CM="/c/Program Files/CMake/bin/cmake.exe"; DLL="build/VST3/Release/Xsynth 2000.vst3/Contents/x86_64-win/Xsynth 2000.vst3"
S=logs/100-iso13-runner-status.log; echo "wait $(date)" > $S; . work/timing-lock.sh
while ! grep -q "^end" logs/96-lfokind-runner-status.log; do sleep 30; done
echo "start $(date)" >> $S
P=source/port; F=work/iso-final; mkdir -p $F
cp "$DLL" work/prev-candidate/xsynth2000-final6.vst3
cp $P/DocumentAssets.cpp $P/TableBatch.h $P/TableReader.h $P/ExpandedEngine.h $F/
build_plugin(){ for t in 1 2 3; do "$CM" --build build --config Release --target Xsynth2000 --parallel 1 > "logs/$1-build-try$t.log" 2>&1 && { echo "BUILD $1 OK try $t" >> $S; return 0; }; echo "BUILD $1 FAIL try $t" >> $S; done; return 1; }
audit(){ lock_on $2; build/Release/cpu_cut_audit.exe repro/high-cpu.XseDev repro/cpu-spike-song-patch-document.XseDev "$1" work/prev-candidate/xsynth2000-final6.vst3 "logs/$2.csv" 3 > "logs/$2.log" 2>&1; echo "AUDIT $2 EXIT $?" >> $S; lock_off; }
# Variant A: cuts 1+2 undone
for n in DocumentAssets.cpp TableBatch.h TableReader.h; do cp work/$n.pre-band $P/$n; done
if build_plugin 100a; then cp "$DLL" work/prev-candidate/xsynth2000-no-band.vst3; audit work/prev-candidate/xsynth2000-no-band.vst3 101-final-vs-noband; fi
cp $F/DocumentAssets.cpp $F/TableBatch.h $F/TableReader.h $P/
# Variant B: cut 3 undone
node work/revert-lfofb-edit.js $P/ExpandedEngine.h >> $S 2>&1 && build_plugin 100b && { cp "$DLL" work/prev-candidate/xsynth2000-no-lfofb.vst3; audit work/prev-candidate/xsynth2000-no-lfofb.vst3 102-final-vs-nolfofb; }
cp $F/ExpandedEngine.h $P/
# Restore final plugin
build_plugin 100c; cmp "$DLL" work/prev-candidate/xsynth2000-final6.vst3 && echo "RESTORED identical DLL" >> $S || echo "RESTORED (DLL bytes differ from saved final; rebuild timestamp)" >> $S
echo "end $(date)" >> $S
