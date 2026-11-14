#!/bin/bash
# T0a finish: read ulsim.c timing sites, then rebuild the repeatability table.
# Does not compile, does not touch /dev/tcm, does not change OAI sources.
exec </dev/null
export LC_ALL=C
set -u

ROOT=/opt/oai/k3_port
RES=$ROOT/results
UL=/opt/oai/openairinterface5g/openair1/SIMULATION/NR_PHY/ulsim.c
PROBE=$RES/t0a_ofdm_probe.txt
STATUS=$RES/t0a_finish_status.txt

mkdir -p "$RES"

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: t0a_finish.sh probe"
  if [[ "$(hostname)" != "k3" ]]; then
    echo "BAD_HOSTNAME $(hostname)"
    exit 1
  fi
  if [[ ! -f "$UL" ]]; then
    echo "MISSING_ULSIM $UL"
    exit 1
  fi
  echo "# ulsim=$UL"
  wc -l "$UL"
  echo "===== includes ====="
  grep -n -E '^[[:space:]]*#include' "$UL" || true
  echo "===== ofdm/dft/fft/demod/meas/phy ====="
  grep -n -E -i 'ofdm|dft|fft|demod|start_meas|stop_meas|printStat|print_meas|phy_procedures|PHY proc|cpu_meas' "$UL" || true
} > "$PROBE"
probe_rc=$?

python3 "$ROOT/parse_meas.py" --repeat "$RES/t0a_rundirs.txt" > "$RES/t0a_repeat.tsv"
repeat_rc=$?

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: t0a_finish.sh status"
  echo "hostname=$(hostname)"
  echo "probe_rc=$probe_rc"
  echo "repeat_rc=$repeat_rc"
  echo "probe_lines=$(wc -l < "$PROBE")"
  echo "repeat_lines=$(wc -l < "$RES/t0a_repeat.tsv")"
  echo "===== repeat ====="
  cat "$RES/t0a_repeat.tsv"
} > "$STATUS"

if [[ "$probe_rc" -ne 0 ]]; then
  exit "$probe_rc"
fi
exit "$repeat_rc"
