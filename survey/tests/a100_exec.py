#!/usr/bin/env python3
"""Run a command on an A100 core of the SpacemiT K3 (k3 board).

usage: a100_exec.py <cpu-list within 8-15> <cmd> [args...]

The kernel only lets "AI threads" onto cpus 8-15: write our TID/PID to
/proc/set_ai_thread first, then taskset the child (it inherits the flag).
"""
import os
import pathlib
import subprocess
import sys

pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
raise SystemExit(subprocess.call(["taskset", "-c", sys.argv[1]] + sys.argv[2:]))
