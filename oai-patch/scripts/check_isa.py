#!/usr/bin/env python3
import os, pathlib, subprocess

print("=== A100 ===")
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
subprocess.call(["taskset", "-c", "8", "sh", "-c", "grep -m1 '^isa' /proc/cpuinfo"])

print("=== X100 (child) ===")
subprocess.call(["taskset", "-c", "0", "sh", "-c", "grep -m1 '^isa' /proc/cpuinfo"])
