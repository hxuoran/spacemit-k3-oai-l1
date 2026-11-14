#!/bin/bash
# k3: run one card's build_and_test.sh and leave a marker.
# Usage (detached):
#   (setsid nohup bash /opt/oai/k3_port/run_selftest.sh T0c >/dev/null 2>&1 &)
# Output: /opt/oai/k3_port/<card>/selftest.out
# Marker: /opt/oai/k3_port/<card>/SELFTEST_DONE (removed at start; holds the last output line)
exec </dev/null
ROOT=/opt/oai/k3_port
CARD=$1
DIR=$ROOT/$CARD
[[ -n "$CARD" && -f "$DIR/build_and_test.sh" ]] || { echo "no $DIR/build_and_test.sh" >&2; exit 2; }
MARK=$DIR/SELFTEST_DONE
OUT=$DIR/selftest.out
rm -f "$MARK"
{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: run_selftest.sh $CARD"
  echo "# oai_head=$(git -C /opt/oai/openairinterface5g rev-parse --short HEAD) dirty_lines=$(git -C /opt/oai/openairinterface5g status --porcelain | wc -l)"
  echo "# cpu4_khz=$(cat /sys/devices/system/cpu/cpu4/cpufreq/scaling_cur_freq 2>/dev/null) cpu8_khz=$(cat /sys/devices/system/cpu/cpu8/cpufreq/scaling_cur_freq 2>/dev/null)"
  bash "$DIR/build_and_test.sh"
  echo "rc=$?"
  echo "# end $(date '+%F %T %Z')"
} > "$OUT" 2>&1
grep '^SELFTEST ' "$OUT" | tail -n 1 > "$MARK"
[[ -s "$MARK" ]] || echo "SELFTEST $CARD FAIL: no verdict line" > "$MARK"
sync
