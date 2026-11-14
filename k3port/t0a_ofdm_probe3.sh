#!/bin/bash
# Locate nr_ofdm_demod_and_rx_rotation and the phy_proc_rx timer brackets.
# Read-only. Three source directories only, plus two named headers.
exec </dev/null
export LC_ALL=C
set -u

OAI=/opt/oai/openairinterface5g
OUT=/opt/oai/k3_port/results/t0a_ofdm_probe3.txt
HDR=$OAI/openair1/PHY/MODULATION/nr_modulation.h
PROC=$OAI/openair1/SCHED_NR/phy_procedures_nr_gNB.c
DEFS=$OAI/openair1/PHY/defs_gNB.h

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: t0a_ofdm_probe3.sh"
  if [[ "$(hostname)" != "k3" ]]; then
    echo "BAD_HOSTNAME $(hostname)"
    exit 1
  fi

  echo "===== header declaration ====="
  awk 'NR>=90 && NR<=170 {printf "%d:%s\n", NR, $0}' "$HDR"

  echo "===== phy_proc_rx brackets ====="
  awk 'NR>=1334 && NR<=1390 {printf "%d:%s\n", NR, $0}' "$PROC"
  echo "----- stop -----"
  awk 'NR>=1468 && NR<=1486 {printf "%d:%s\n", NR, $0}' "$PROC"

  echo "===== defs_gNB ofdm/dft/phy_proc_rx ====="
  if [[ -f "$DEFS" ]]; then
    grep -n -E 'ofdm|dft|phy_proc_rx|rx_dft' "$DEFS" || true
  else
    echo "ABSENT $DEFS"
  fi

  echo "===== MODULATION directory ====="
  ls -1 "$OAI/openair1/PHY/MODULATION"

  echo "===== symbol in MODULATION, nr_phy_common, SCHED_NR ====="
  for dir in \
    "$OAI/openair1/PHY/MODULATION" \
    "$OAI/openair1/PHY/nr_phy_common" \
    "$OAI/openair1/SCHED_NR"
  do
    if [[ -d "$dir" ]]; then
      echo "DIR $dir"
      grep -n -R --include='*.c' --include='*.h' -E 'nr_ofdm_demod_and_rx_rotation' "$dir" || true
    else
      echo "ABSENT_DIR $dir"
    fi
  done
} > "$OUT"

echo "WROTE $OUT"
wc -l "$OUT"
