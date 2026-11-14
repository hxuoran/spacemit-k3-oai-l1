#!/usr/bin/env python3
import os, pathlib, subprocess, sys

def compile_all():
    for src, out, march in [
        ("/tmp/cn_lmul_bench.c", "/tmp/cn_lmul_bench", "rv64gcv_zba_zbb_zvbb"),
        ("/tmp/mpass_lmul_bench.c", "/tmp/mpass_lmul_bench", "rv64gcv_zba_zbb_zvbb"),
    ]:
        r = subprocess.call(["gcc", "-O3", f"-march={march}", "-o", out, src])
        print("compile", out, r)
        if r:
            return r
    return 0

def run_a100(cmd):
    pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
    print("A100", open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip())
    return subprocess.call(["taskset", "-c", "8-15"] + cmd)

def main():
    if compile_all():
        return 1
    print("=== A100 CN ===")
    run_a100(["/tmp/cn_lmul_bench"])
    print("=== A100 mPass ===")
    run_a100(["/tmp/mpass_lmul_bench"])
    return 0

if __name__ == "__main__":
    # When invoked as child for X100 only:
    if len(sys.argv) > 1 and sys.argv[1] == "x100":
        subprocess.call(["taskset", "-c", "0-7", "/tmp/cn_lmul_bench"])
        subprocess.call(["taskset", "-c", "0-7", "/tmp/mpass_lmul_bench"])
        return
    raise SystemExit(main())
