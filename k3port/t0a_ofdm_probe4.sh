#!/bin/bash
# Read nr_ofdm_demod_and_rx_rotation in slot_fep_nr.c. Read-only.
exec </dev/null
export LC_ALL=C
set -u

OAI=/opt/oai/openairinterface5g
SRC=$OAI/openair1/PHY/MODULATION/slot_fep_nr.c
OUT=/opt/oai/k3_port/results/t0a_ofdm_probe4.txt

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: t0a_ofdm_probe4.sh"
  if [[ "$(hostname)" != "k3" ]]; then
    echo "BAD_HOSTNAME $(hostname)"
    exit 1
  fi
  echo "# file=$SRC"
  wc -l "$SRC"
  echo "===== meas/dft/ofdm lines ====="
  grep -n -E -i 'start_meas|stop_meas|dft|fft|ofdm|printStat|time_stats' "$SRC" || true
  echo "===== function body 170-360 ====="
  awk 'NR>=170 && NR<=360 {printf "%d:%s\n", NR, $0}' "$SRC"
} > "$OUT"

echo "WROTE $OUT"
wc -l "$OUT"
