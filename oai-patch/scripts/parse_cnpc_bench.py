#!/usr/bin/env python3
import glob
import pathlib
import re
import statistics as st
import subprocess


def ensure_a100():
    p = pathlib.Path("/tmp/a100_cnpc.txt")
    if not p.exists() or p.stat().st_size < 1000:
        with open("/tmp/a100_cnpc.txt", "w") as out:
            subprocess.check_call(["python3", "/tmp/run_a100_once.py"], stdout=out, stderr=subprocess.STDOUT)


def summarize(tag, path):
    t = pathlib.Path(path).read_text(errors="replace")
    print("====", tag, "bytes", len(t), "====")
    for pat in [
        "SpacemiT",
        "bnProcPc",
        "cnProcPc",
        "llr2bit",
        "llrRes2",
        "cnProc (",
        "cn2bn",
        "bn2cn",
        "Decoding time mean",
    ]:
        print(" has", pat, ":", pat in t)
    dec = [float(x) for x in re.findall(r"Decoding time mean:\s+([0-9.]+) us", t)]
    print(" decode", round(st.mean(dec), 1) if dec else None, "n", len(dec))
    for n in [
        r"cnProc \(per iteration\)",
        r"cn2bnProcBuf \(per iteration\)",
        r"bn2cnProcBuf \(per iteration\)",
        r"bnProcPc",
        r"bnProc ",
        r"cnProcPc",
        r"llr2bit",
        r"llrRes2llrOut",
        r"llr2llrProcBuf",
        r"llr2CnProcBuf",
    ]:
        vals = [float(x) for x in re.findall(n + r"[^:]*:\s+([0-9.]+) us;", t)]
        if vals:
            print(f"  {n}: avg={st.mean(vals):.2f} n={len(vals)}")


def main():
    ensure_a100()
    summarize("X100", "/tmp/x100_cnpc.txt")
    summarize("A100", "/tmp/a100_cnpc.txt")
    fs = glob.glob(
        "/opt/oai/openairinterface5g/cmake_targets/ran_build/build/**/ldpc_spacemit.dir/flags.make",
        recursive=True,
    )
    print("flags files", fs)
    for f in fs[:1]:
        txt = open(f, encoding="utf-8", errors="replace").read()
        print("PROFILE" in txt or "SPACEMIT_LDPC_PROFILE" in txt, txt[txt.find("DEFINES") : txt.find("DEFINES") + 200] if "DEFINES" in txt else txt[:300])
    print("DONE_PARSE")


if __name__ == "__main__":
    main()
