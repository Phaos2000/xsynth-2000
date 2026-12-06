#!/bin/bash
# Interleaved rounds, all variants on the same core (3), distortion 6.
for r in 1 2 3 4; do for v in all no1 no2 no3 no4 no5 no6; do XSYNTH_AUDIT_CPU=3 ./routes-$v r$r-$v.csv 0.5 6 > /dev/null 2>&1; done; echo "round $r $(date)" >> progress.txt; done; echo done > iso.done
