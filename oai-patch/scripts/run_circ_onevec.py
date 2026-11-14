#!/usr/bin/env python3
import os, pathlib, subprocess
subprocess.check_call(
    ["gcc", "-O3", "-march=rv64gcv_zba_zbb_zvbb", "-o", "/tmp/circ_onevec_bench", "/tmp/circ_onevec_bench.c"]
)
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print("A100", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
raise SystemExit(subprocess.call(["taskset", "-c", "8-15", "/tmp/circ_onevec_bench"]))
