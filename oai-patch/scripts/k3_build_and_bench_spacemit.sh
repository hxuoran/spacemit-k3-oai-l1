#!/bin/bash
# Build libldpc_spacemit on K3 and bench vs default libldpc (SIMDe).
set -euo pipefail
OAI=${OAI:-/opt/oai/openairinterface5g}
BUILD=$OAI/cmake_targets/ran_build/build
PATCH_ROOT=${PATCH_ROOT:-/opt/oai/spacemit-oai-patch}
LOG=${LOG:-/opt/oai/spacemit_ldpc_bench.log}

python3 "$PATCH_ROOT/scripts/apply_spacemit_ldpc_patch.py" "$OAI" "$PATCH_ROOT"

cd "$BUILD"
# Reconfigure in existing build dir so ldpc_spacemit appears
cmake . >/tmp/spacemit_cmake_reconf.log 2>&1 || {
  echo "cmake reconfigure failed; see /tmp/spacemit_cmake_reconf.log"
  tail -50 /tmp/spacemit_cmake_reconf.log
  exit 1
}

ninja ldpc_spacemit ldpc ldpctest 2>&1 | tee /tmp/spacemit_ninja_ldpc.log
test -f "$BUILD/libldpc_spacemit.so"

run_simde_x100() {
  echo "==== BENCH SIMDe_X100 $(date -Is) ===="
  export SPACEMIT_NO_HMP=1
  cd "$BUILD"
  taskset -c 0-7 ./ldpctest -n 20 -s 0 -S 1 -l 8448 -r 1 -d 3 -i 5
}

run_rvv_a100() {
  echo "==== BENCH RVV_A100 $(date -Is) ===="
  unset SPACEMIT_NO_HMP || true
  cd "$BUILD"
  python3 - <<'PY'
import os, pathlib, subprocess
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print("HMP", os.getpid(), open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
subprocess.run(["taskset","-c","8-15","./ldpctest","-v","_spacemit","-n","20","-s","0","-S","1","-l","8448","-r","1","-d","3","-i","5"], check=False)
PY
}

run_rvv_x100() {
  echo "==== BENCH RVV_X100 $(date -Is) ===="
  export SPACEMIT_NO_HMP=1
  cd "$BUILD"
  taskset -c 0-7 ./ldpctest -v _spacemit -n 20 -s 0 -S 1 -l 8448 -r 1 -d 3 -i 5
}

{
  echo "==== START spacemit LDPC bench $(date -Is) host=$(hostname) ===="
  grep -E 'model name|isa' /proc/cpuinfo | head -4
  echo "--- SIMDe X100 ---"
  run_simde_x100 || true
  echo "--- RVV A100 ---"
  run_rvv_a100 || true
  echo "--- RVV X100 ---"
  run_rvv_x100 || true
  echo "==== END $(date -Is) ===="
} 2>&1 | tee "$LOG"

echo "log: $LOG"
