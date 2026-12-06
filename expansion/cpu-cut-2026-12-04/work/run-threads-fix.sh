#!/bin/bash
# Runner 5: waits for runner 4, rebuilds and verifies the threads candidate with the helper start-race fix.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/95-threads-fix-runner-status.log; echo "wait $(date)" > $S
while ! grep -q "^end" logs/91-lfotime-runner-status.log; do sleep 30; done
echo "start $(date)" >> $S
bash work/verify-threads.sh 95
{ tail -1 logs/95a-dsp-gate.log; tail -3 logs/95b-build-all.log; grep "tests passed" logs/95c-ctest-all.log; } >> $S 2>&1
(cd work/threads-src && ../build-threads-gate/Release/xsynth_dsp_validation.exe tests/reference-audio) > logs/95d-threads-reference.log 2>&1; echo "THREADS REF EXIT $?" >> $S
echo "end $(date)" >> $S
