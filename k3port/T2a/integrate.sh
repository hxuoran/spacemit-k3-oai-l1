#!/bin/bash
# k3: add the dfts_spacemit CMake target (apply_T2a.py), build it, and run
# nr_ulsim / nr_dlsim once per point with --loader.dfts.shlibversion _spacemit.
# No commit here. Detach with:
#   (setsid nohup bash /opt/oai/k3_port/T2a/integrate.sh >/dev/null 2>&1 &)
# Marker: /opt/oai/k3_port/T2a/INTEGRATE_DONE (removed at start).
exec </dev/null
export LC_ALL=C
export SPACEMIT_NO_HMP=1
ulimit -c 0
ROOT=/opt/oai/k3_port
OAI=/opt/oai/openairinterface5g
BUILD=$OAI/cmake_targets/ran_build/build
D=$ROOT/T2a
OUT=$D/integrate.out
MARK=$D/INTEGRATE_DONE
rm -f "$MARK"

run_ul() {
  local prb=$1
  local f=$D/integ_ul${prb}.txt
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cores=4-7 cmd: nr_ulsim -R $prb ldpc=_spacemit dfts=_spacemit" > "$f"
  timeout 300 taskset -c 4-7 ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R "$prb" -r "$prb" -W 1 -y 1 -z 1 -P \
    --loader.ldpc.shlibversion _spacemit --loader.dfts.shlibversion _spacemit >> "$f" 2>&1
  echo "exit=$?" >> "$f"
  echo "== ul $prb PRB"
  grep -E 'n_errors|Total PHY proc rx|gNB OFDM demod|^exit=|dfts|PUSCH test' "$f" | cut -c1-150
}

run_dl() {
  local prb=$1
  local f=$D/integ_dl${prb}.txt
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cores=4-7 cmd: nr_dlsim -R $prb dfts=_spacemit" > "$f"
  timeout 300 taskset -c 4-7 ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R "$prb" -b "$prb" -x 1 -y 1 -z 1 -P \
    --loader.dfts.shlibversion _spacemit >> "$f" 2>&1
  echo "exit=$?" >> "$f"
  echo "== dl $prb PRB"
  grep -E 'n_errors|^PHY proc tx|OFDM_MOD|RX_DFT_STATS|^exit=|dfts|PDSCH test' "$f" | cut -c1-150
}

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: T2a/integrate.sh"
  if ! python3 "$D/apply_T2a.py" "$OAI"; then
    echo "apply_T2a.py failed"
    echo "FAIL apply" > "$MARK"
    exit 1
  fi
  echo "--- git status"
  git -C "$OAI" status --porcelain
  git -C "$OAI" diff --stat
  echo "--- ninja dfts_spacemit"
  ninja -C "$BUILD" dfts_spacemit > "$D/ninja_dfts_spacemit.log" 2>&1
  nrc=$?
  echo "ninja_rc=$nrc"
  tail -n 6 "$D/ninja_dfts_spacemit.log"
  if [[ "$nrc" -ne 0 ]]; then
    echo "FAIL ninja" > "$MARK"
    exit 1
  fi
  ls -la "$BUILD/libdfts_spacemit.so" "$BUILD/libdfts.so"
  nm -D "$BUILD/libdfts_spacemit.so" | grep -E ' T (i?dft_implementation)$'
  echo "--- how many targets would ninja rebuild for the regression set now"
  ninja -C "$BUILD" -n nr_ulsim nr_dlsim ldpctest ldpc ldpc_orig ldpc_spacemit dfts | tail -n 2
  cd "$BUILD" || exit 1
  run_ul 51
  run_ul 106
  run_ul 273
  run_dl 106
  run_dl 273
  echo "# end $(date '+%F %T %Z')"
} > "$OUT" 2>&1
echo "done" > "$MARK"
sync
