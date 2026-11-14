#!/bin/bash
set -euo pipefail
gcc -O3 -march=rv64gcv_zba_zbb_zvbb -o /tmp/cn_lmul_bench /tmp/cn_lmul_bench.c
gcc -O3 -march=rv64gcv_zba_zbb_zvbb -o /tmp/mpass_lmul_bench /tmp/mpass_lmul_bench.c
echo "=== X100 ==="
taskset -c 0-7 /tmp/cn_lmul_bench
taskset -c 0-7 /tmp/mpass_lmul_bench
echo "=== A100 ==="
python3 - <<'PY'
import os, pathlib, subprocess
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print("allowed", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
subprocess.check_call(["taskset", "-c", "8-15", "/tmp/cn_lmul_bench"])
subprocess.check_call(["taskset", "-c", "8-15", "/tmp/mpass_lmul_bench"])
PY
