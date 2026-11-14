#!/usr/bin/env python3
import re, statistics as st, pathlib, subprocess, os

def ensure_benches():
    a = pathlib.Path("/tmp/a100_cnpc2.txt")
    x = pathlib.Path("/tmp/x100_cnpc2.txt")
    if not a.exists() or a.stat().st_size < 1000:
        with open("/tmp/a100_cnpc2.txt", "w") as f:
            subprocess.call(["python3", "/tmp/run_a100_once.py"], stdout=f, stderr=subprocess.STDOUT)
    if not x.exists() or x.stat().st_size < 1000:
        os.chdir("/opt/oai/openairinterface5g/cmake_targets/ran_build/build")
        env = os.environ.copy()
        env["SPACEMIT_NO_HMP"] = "1"
        with open("/tmp/x100_cnpc2.txt", "w") as f:
            subprocess.call(
                [
                    "taskset", "-c", "0-7", "./ldpctest",
                    "-v", "_spacemit", "-n", "20", "-s", "0", "-S", "1",
                    "-t", "0.2", "-l", "8448", "-r", "1", "-d", "3", "-i", "5",
                ],
                stdout=f, stderr=subprocess.STDOUT, env=env,
            )

def mean_re(text, pat):
    vals = [float(x) for x in re.findall(pat, text)]
    return round(st.mean(vals), 1) if vals else None

def main():
    ensure_benches()
    for tag, path in [("X100", "/tmp/x100_cnpc2.txt"), ("A100", "/tmp/a100_cnpc2.txt")]:
        t = pathlib.Path(path).read_text(errors="replace")
        print(
            tag,
            "decode", mean_re(t, r"Decoding time mean:\s+([0-9.]+) us"),
            "llr2bit", mean_re(t, r"llr2bit:\s+([0-9.]+) us;"),
            "cn", mean_re(t, r"cnProc \(per iteration\):\s+([0-9.]+) us;"),
            "cn2bn", mean_re(t, r"cn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
            "bn2cn", mean_re(t, r"bn2cnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
            "bnPc", mean_re(t, r"bnProcPc:\s+([0-9.]+) us;"),
            "bn", mean_re(t, r"bnProc :\s+([0-9.]+) us;"),
        )
    print("DONE")

if __name__ == "__main__":
    main()
