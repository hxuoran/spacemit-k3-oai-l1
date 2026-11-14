#!/usr/bin/env python3
import os, pathlib, subprocess

subprocess.check_call(
    ["gcc", "-O3", "-march=rv64gcv_zba_zbb_zvbb", "-o", "/tmp/vlen1024_bench", "/tmp/vlen1024_bench.c"]
)
print("=== X100 ===")
subprocess.call(["taskset", "-c", "0-7", "/tmp/vlen1024_bench"])
print("=== A100 ===")
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print("allowed", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
raise SystemExit(subprocess.call(["taskset", "-c", "8-15", "/tmp/vlen1024_bench"]))
