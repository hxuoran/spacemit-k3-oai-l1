#!/usr/bin/env python3
import os, pathlib, subprocess
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
print("allowed", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
raise SystemExit(subprocess.call(["taskset", "-c", "8-15", "/tmp/packed_vsm_bench"]))
