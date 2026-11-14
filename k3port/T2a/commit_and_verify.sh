#!/bin/bash
# k3: commit T2a (CMake target + dfts_spacemit.c) on k3-port, then run the
# regression twice: with the new DFT library on every point, and with the stock
# library (to show the default path and the updated verify.sh are unchanged).
# The baseline is not rewritten here.
# Detach with:
#   (setsid nohup bash /opt/oai/k3_port/T2a/commit_and_verify.sh >/dev/null 2>&1 &)
# Marker: /opt/oai/k3_port/T2a/COMMIT_VERIFY_DONE (removed at start).
exec </dev/null
ROOT=/opt/oai/k3_port
OAI=/opt/oai/openairinterface5g
D=$ROOT/T2a
OUT=$D/commit_and_verify.out
MARK=$D/COMMIT_VERIFY_DONE
rm -f "$MARK"

show_table() {
  local rd=$1
  echo "--- $rd"
  cat "$rd/META.txt"
  awk -F'\t' '!/^#/ {print $1 "\t" $2 "\t" $7 "\t" $18 "\t" $19 "\t" $14 "\t" $16}' "$rd/table.tsv"
}

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: T2a/commit_and_verify.sh"
  cd "$OAI" || { echo "cd failed"; exit 1; }
  st=$(git status --porcelain | sort)
  want=$(printf '%s\n%s' ' M CMakeLists.txt' '?? openair1/PHY/TOOLS/dfts_spacemit.c' | sort)
  echo "status_before:"
  echo "$st"
  if [[ "$st" == "$want" ]]; then
    git add CMakeLists.txt openair1/PHY/TOOLS/dfts_spacemit.c
    git -c user.name=k3-port -c user.email=k3-port@k3.local commit -q \
      -m "k3 T2a: libdfts_spacemit.so, FFTW single-precision DFT backend with RVV int16/float conversion" \
      -m "riscv64 only. Selected with --loader.dfts.shlibversion _spacemit; the stock libdfts.so is untouched. Scale 1/sqrt(N) both directions, scale_flag ignored, as in oai_dfts.c. Float path quantizes once at the end (round to nearest even, saturate to int16)."
    echo "commit_rc=$?"
  elif [[ -z "$st" ]]; then
    echo "tree clean, nothing to commit"
  else
    echo "unexpected tree state, not committing"
    echo "ABORT" > "$MARK"
    exit 1
  fi
  git log --oneline -n 3
  echo "=== regression with K3_DFTS_SUFFIX=_spacemit"
  K3_DFTS_SUFFIX=_spacemit bash "$ROOT/verify.sh" T2a
  echo "verify_rc=$?"
  rd1=$(cat "$ROOT/LAST_RUNDIR")
  echo "=== regression with the stock libdfts.so"
  bash "$ROOT/verify.sh" T2a_stock --no-build
  echo "verify_rc=$?"
  rd2=$(cat "$ROOT/LAST_RUNDIR")
  echo "=== name cluster total_phy_proc_rx_us ofdm_demod_us ul_chain_us phy_proc_tx_us rx_dft_stats_us"
  show_table "$rd1"
  show_table "$rd2"
  echo "status_after: [$(git status --porcelain)]"
  echo "# end $(date '+%F %T %Z')"
} > "$OUT" 2>&1
echo "done" > "$MARK"
sync
