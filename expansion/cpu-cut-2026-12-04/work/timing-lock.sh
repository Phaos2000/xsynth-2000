# Shared timing lock (coordinator request 2026-12-05): other Xsynth threads start no builds while BUILD.lock exists.
L="<expansion>/artifacts/BUILD.lock"; OWN=0
trap '[ $OWN = 1 ] && rm -f "$L"' EXIT
lock_on(){ while [ -e "$L" ]; do sleep 30; done
  printf 'CPU timing\r\n%s\r\nxsynth2000-cpu-phase3 %s\r\n' "$(date)" "$1" > "$L"; OWN=1; echo "LOCK ON $1 $(date)" >> $S
  # let Xsynth builds already running finish (at most 20 minutes)
  for i in $(seq 1 40); do ps -ef | grep -v grep | grep -q 'cmake.exe.*--build' || break; sleep 30; done; echo "LOCK READY $(date)" >> $S; }
lock_off(){ rm -f "$L"; OWN=0; echo "LOCK OFF $(date)" >> $S; }
