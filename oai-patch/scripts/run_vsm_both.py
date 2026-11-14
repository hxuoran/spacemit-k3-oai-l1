#!/usr/bin/env python3
import os, pathlib, subprocess, sys

def run_a100():
    pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
    print("A100 allowed", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
    return subprocess.call(["taskset", "-c", "8-15", "/tmp/packed_vsm_bench"])

def run_x100():
    env = os.environ.copy()
    # fresh process without AI thread
    return subprocess.call(["taskset", "-c", "0-7", "/tmp/packed_vsm_bench"])

if __name__ == "__main__":
    print("=== A100 ===")
    sys.exit(run_a100() if "a100" in sys.argv else 0)
