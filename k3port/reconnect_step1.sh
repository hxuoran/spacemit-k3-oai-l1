#!/bin/bash
# k3: after a reconnect/reboot, record the board state and rerun the baseline
# regression without building. Detach with:
#   (setsid nohup bash /opt/oai/k3_port/reconnect_step1.sh >/dev/null 2>&1 &)
# Marker: /opt/oai/k3_port/RECONNECT_DONE (removed at start).
exec </dev/null
ROOT=/opt/oai/k3_port
OUT=$ROOT/results/reconnect_$(date +%Y%m%d_%H%M%S).txt
MARK=$ROOT/RECONNECT_DONE
rm -f "$MARK"
{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: reconnect_step1.sh"
  uptime
  cd /opt/oai/openairinterface5g || { echo "cd failed"; exit 1; }
  echo "branch=$(git rev-parse --abbrev-ref HEAD) head=$(git rev-parse --short HEAD) dirty_lines=$(git status --porcelain | wc -l)"
  echo "governor_cpu4=$(cat /sys/devices/system/cpu/cpu4/cpufreq/scaling_governor 2>/dev/null)"
  echo "governor_cpu8=$(cat /sys/devices/system/cpu/cpu8/cpufreq/scaling_governor 2>/dev/null)"
  echo "set_ai_thread=$(ls /proc/set_ai_thread 2>/dev/null)"
  # let boot-time activity settle before timing anything
  sleep 30
  uptime
  bash "$ROOT/verify.sh" baseline --no-build
  echo "verify_rc=$?"
  echo "rundir=$(cat $ROOT/LAST_RUNDIR 2>/dev/null)"
} > "$OUT" 2>&1
echo "$OUT" > "$MARK"
sync
