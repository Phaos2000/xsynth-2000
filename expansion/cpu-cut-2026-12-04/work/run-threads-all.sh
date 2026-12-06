#!/bin/bash
# Detached runner (survives the Claude session): gate/build/tests, then bit-exact check, then timing.
A="<cpu-cut>"; cd "$A"
export TEMP="<cpu-cut>\tmp" TMP="$TEMP"
S=logs/78-threads-runner-status.log; echo "start $(date)" > $S
bash work/verify-threads.sh 78
{ tail -1 logs/78a-dsp-gate.log; tail -1 logs/78b-build-all.log; grep "tests passed\|tests failed" logs/78c-ctest-all.log; tail -1 logs/78c-ctest-all.log; } >> $S
work/build-threads/Release/cpu_threads_check.exe check 6 > logs/79-threads-check.log 2>&1; echo "CHECK EXIT $?" >> $S; tail -3 logs/79-threads-check.log >> $S
work/build-threads/Release/cpu_threads_check.exe time 1 6 > logs/80-threads-time.log 2>&1; echo "TIME EXIT $?" >> $S
echo "end $(date)" >> $S
