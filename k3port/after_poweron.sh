#!/bin/bash
# First thing to run on k3 after the board is powered on and the new k3port
# files have been copied to /opt/oai/k3_port. Snapshot, then the short tests
# in order. Does not restart T1: that compile fills cpus 0-7 for hours and
# would invalidate the timing runs.
# Snapshot: /opt/oai/k3_port/results/poweron_<stamp>.txt
exec </dev/null
export LC_ALL=C
# 不要在这里 export SPACEMIT_NO_HMP。libk3rt 看到它会拒绝进入 A100，
# T6 的自测就会全失败。各卡自己的脚本在需要时再设。

ROOT=/opt/oai/k3_port
OAI=/opt/oai/openairinterface5g
STAMP=$(date '+%Y%m%d_%H%M%S')
OUT=$ROOT/results/poweron_${STAMP}.txt
mkdir -p "$ROOT/results"

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z')"
  echo "# uptime=$(uptime)"
  echo "# oai_head=$(git -C "$OAI" rev-parse --short HEAD 2>/dev/null) dirty_lines=$(git -C "$OAI" status --porcelain | wc -l)"
  echo "--- process names (no command lines)"
  ps -eo pid,comm | grep -E 'ninja|cmake|nr_ulsim|nr_dlsim|run_t1|test_k3rt' | grep -v grep || true
  echo "--- T1"
  if [[ -f "$ROOT/T1/T1_DONE" ]]; then
    echo "T1_DONE present"
    cat "$ROOT/T1/T1_DONE"
  else
    echo "T1_DONE absent (the 09:46 run was interrupted when the board went offline)"
    tail -n 4 "$ROOT/T1/run_t1.log" 2>/dev/null || true
    tail -n 2 "$ROOT/T1/vec_o2.log" 2>/dev/null || true
  fi
  echo "--- dmesg last 20"
  dmesg | tail -n 20
} > "$OUT" 2>&1

busy=0
pgrep -x ninja >/dev/null && busy=1
pgrep -x cmake >/dev/null && busy=1
pgrep -x nr_ulsim >/dev/null && busy=1
pgrep -x nr_dlsim >/dev/null && busy=1
if [[ "$busy" -eq 1 ]]; then
  echo "BUSY: snapshot is $OUT. No test started." | tee -a "$OUT"
  exit 2
fi

echo "idle. Order: T6 self-test, T3a self-test, T4a integrate. T1 stays stopped." | tee -a "$OUT"

if [[ -f "$ROOT/T6/build_and_test.sh" ]]; then
  bash "$ROOT/run_selftest.sh" T6
  echo "T6 $(cat "$ROOT/T6/SELFTEST_DONE" 2>/dev/null)" | tee -a "$OUT"
fi

if [[ -f "$ROOT/T3a/build_and_test.sh" ]]; then
  bash "$ROOT/run_selftest.sh" T3a
  echo "T3a $(cat "$ROOT/T3a/SELFTEST_DONE" 2>/dev/null)" | tee -a "$OUT"
else
  echo "T3a skipped: no build_and_test.sh" | tee -a "$OUT"
fi

if [[ -f "$ROOT/T4a/integrate_and_verify.sh" ]]; then
  bash "$ROOT/T4a/integrate_and_verify.sh"
  echo "T4a $(cat "$ROOT/T4a/INTEGRATE_DONE" 2>/dev/null)" | tee -a "$OUT"
fi

{
  echo "--- T1 was not started"
  echo "After the lines above are reviewed, resume it with:"
  echo "  bash /opt/oai/k3_port/T1/run_t1.sh"
  echo "Do not run another timing test while that compile is using cpus 0-7."
} | tee -a "$OUT"
sync
