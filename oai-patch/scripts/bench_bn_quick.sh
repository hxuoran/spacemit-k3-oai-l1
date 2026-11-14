#!/bin/bash
set -euo pipefail
LOG=${LOG:-/opt/oai/spacemit_ldpc_bench_mpass.log}
OAI=${OAI:-/opt/oai/openairinterface5g}
PATCH=${PATCH:-/opt/oai/spacemit-oai-patch}
BUILD=$OAI/cmake_targets/ran_build/build
bash "$PATCH/scripts/apply_all_spacemit.sh" "$OAI" "$PATCH"
cd "$BUILD"
ninja ldpc_spacemit
cd "$BUILD"
{
  echo "==== START bnProc RVV $(date -Is) ===="
  echo "--- SIMDe X100 ---"
  export SPACEMIT_NO_HMP=1
  # -S is n_segments (not SNR span); -t is SNR step; loop stops at first BLER=0
  taskset -c 0-7 ./ldpctest -n 20 -s 0 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5
  echo "--- RVV cn+bn X100 ---"
  export SPACEMIT_NO_HMP=1
  taskset -c 0-7 ./ldpctest -v _spacemit -n 20 -s 0 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5
  echo "--- RVV cn+bn A100 ---"
  unset SPACEMIT_NO_HMP || true
  python3 - <<'PY'
import os, pathlib, subprocess
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print("HMP", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
subprocess.run([
    "taskset", "-c", "8-15", "./ldpctest", "-v", "_spacemit",
    "-n", "20", "-s", "0", "-S", "1", "-t", "0.2", "-l", "8448", "-r", "1", "-d", "3", "-i", "5",
], check=False)
PY
  echo "==== END $(date -Is) ===="
} 2>&1 | tee "$LOG"
echo BENCH_BN_DONE
