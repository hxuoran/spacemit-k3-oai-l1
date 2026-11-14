#!/bin/bash
# Read the gNB OFDM-demod call in ulsim.c and the function it calls.
# Read-only. Does not compile, does not touch /dev/tcm, does not change sources.
exec </dev/null
export LC_ALL=C
set -u

OAI=/opt/oai/openairinterface5g
UL=$OAI/openair1/SIMULATION/NR_PHY/ulsim.c
OUT=/opt/oai/k3_port/results/t0a_ofdm_probe2.txt

dump_range() {
  local file=$1
  local lo=$2
  local hi=$3
  echo "===== $file $lo-$hi ====="
  awk -v lo="$lo" -v hi="$hi" 'NR>=lo && NR<=hi {printf "%d:%s\n", NR, $0}' "$file"
}

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: t0a_ofdm_probe2.sh"
  if [[ "$(hostname)" != "k3" ]]; then
    echo "BAD_HOSTNAME $(hostname)"
    exit 1
  fi

  echo "===== function containing the demod call ====="
  awk 'NR<1463 && /^[A-Za-z_].*\(/ && $0 !~ /;/ {line=NR; text=$0} END {printf "%d:%s\n", line, text}' "$UL"
  dump_range "$UL" 1440 1480
  dump_range "$UL" 1710 1760

  mods=(
    "$OAI/openair1/PHY/MODULATION/nr_modulation.h"
    "$OAI/openair1/PHY/MODULATION/nr_modulation.c"
    "$OAI/openair1/PHY/MODULATION/ofdm_mod.c"
    "$OAI/openair1/SCHED_NR/phy_procedures_nr_gNB.c"
    "$OAI/openair1/SCHED_NR/phy_procedures_nr_gNB.h"
  )
  for f in "${mods[@]}"; do
    if [[ -f "$f" ]]; then
      echo "===== PRESENT $f ====="
      grep -n -E 'nr_ofdm_demod_and_rx_rotation|phy_procedures_gNB_uespec_RX|phy_proc_rx|rx_dft|OFDM_DEMOD|start_meas' "$f" || true
    else
      echo "===== ABSENT $f ====="
    fi
  done
} > "$OUT"

echo "WROTE $OUT"
wc -l "$OUT"
