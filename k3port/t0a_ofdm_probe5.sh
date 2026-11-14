#!/bin/bash
# Read nr_symbol_fep_ul, confirm the OAI tree is untouched, list k3_port files.
# Read-only. Does not touch /dev/tcm or backup contents.
exec </dev/null
export LC_ALL=C
set -u

OAI=/opt/oai/openairinterface5g
SRC=$OAI/openair1/PHY/MODULATION/slot_fep_nr.c
OUT=/opt/oai/k3_port/results/t0a_ofdm_probe5.txt

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: t0a_ofdm_probe5.sh"
  if [[ "$(hostname)" != "k3" ]]; then
    echo "BAD_HOSTNAME $(hostname)"
    exit 1
  fi
  echo "===== nr_symbol_fep_ul ====="
  awk 'NR>=120 && NR<=169 {printf "%d:%s\n", NR, $0}' "$SRC"
  echo "===== oai git ====="
  cd "$OAI"
  echo "HEAD $(git rev-parse HEAD)"
  echo "BRANCH $(git branch --show-current)"
  echo "STATUS"
  git status --short
  echo "===== k3_port files (backup pruned) ====="
  find /opt/oai/k3_port -path '/opt/oai/k3_port/backup' -prune -o -path '/opt/oai/k3_port/backup/*' -prune -o -type f -print | sort
} > "$OUT"

echo "WROTE $OUT"
wc -l "$OUT"
