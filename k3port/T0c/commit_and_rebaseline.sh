#!/bin/bash
# k3: commit the T0c change (ulsim.c only) on k3-port, then rerun the full
# regression and rewrite baseline.tsv (the table gains two columns and the
# nr_ulsim binary changed). judge still gates against the old baseline.
# Detach with:
#   (setsid nohup bash /opt/oai/k3_port/T0c/commit_and_rebaseline.sh >/dev/null 2>&1 &)
# Marker: /opt/oai/k3_port/T0c/REBASE_DONE (removed at start).
exec </dev/null
ROOT=/opt/oai/k3_port
OAI=/opt/oai/openairinterface5g
MARK=$ROOT/T0c/REBASE_DONE
OUT=$ROOT/T0c/rebaseline.out
rm -f "$MARK"
{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: T0c/commit_and_rebaseline.sh"
  cd "$OAI" || { echo "cd failed"; exit 1; }
  st=$(git status --porcelain)
  echo "status_before: [$st]"
  if [[ "$st" == " M openair1/SIMULATION/NR_PHY/ulsim.c" ]]; then
    git add openair1/SIMULATION/NR_PHY/ulsim.c
    git -c user.name=k3-port -c user.email=k3-port@k3.local commit -q \
      -m "k3 T0c: time gNB OFDM demod + RX rotation in nr_ulsim -P" \
      -m "Local time_stats_t around nr_ofdm_demod_and_rx_rotation, reset per SNR point with phy_proc_rx, printed next to Total PHY proc rx. Simulator only; no PHY code changed."
    echo "commit_rc=$?"
  elif [[ -z "$st" ]]; then
    echo "tree clean, nothing to commit"
  else
    echo "unexpected tree state, not committing"
    echo "ABORT" > "$MARK"
    exit 1
  fi
  git log --oneline -n 3
  [[ -f "$ROOT/baseline.tsv.pre_T0c" ]] || cp -p "$ROOT/baseline.tsv" "$ROOT/baseline.tsv.pre_T0c"
  bash "$ROOT/verify.sh" T0c --set-baseline
  echo "verify_rc=$?"
  rd=$(cat "$ROOT/LAST_RUNDIR" 2>/dev/null)
  echo "rundir=$rd"
  echo "--- name cluster total_phy_proc_rx_us ofdm_demod_us ul_chain_us phy_proc_tx_us"
  awk -F'\t' '!/^#/ {print $1 "\t" $2 "\t" $7 "\t" $18 "\t" $19 "\t" $14}' "$rd/table.tsv"
  echo "--- baseline.tsv header"
  head -n 2 "$ROOT/baseline.tsv"
  echo "status_after: [$(git status --porcelain)]"
} > "$OUT" 2>&1
tail -n 1 "$ROOT/VERIFY_DONE" > "$MARK" 2>/dev/null || echo "no verdict" > "$MARK"
sync
