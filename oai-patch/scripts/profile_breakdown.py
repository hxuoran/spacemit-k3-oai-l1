#!/usr/bin/env python3
"""Summarize ldpctest SPACEMIT_LDPC_PROFILE stage costs (k3)."""
import re, statistics as st, pathlib, sys

def means(text, pat):
    vals = [float(x) for x in re.findall(pat, text)]
    return st.mean(vals) if vals else None

def analyze(path, tag, iters_assumed=6):
    t = pathlib.Path(path).read_text(errors="replace")
    dec = means(t, r"Decoding time mean:\s+([0-9.]+) us")
    stages = {
        "cn": means(t, r"cnProc \(per iteration\):\s+([0-9.]+) us;"),
        "cnPc": means(t, r"cnProcPc \(per iteration\):\s+([0-9.]+) us;"),
        "bn": means(t, r"bnProc \(per iteration\):\s+([0-9.]+) us;"),
        "bnPc": means(t, r"bnProcPc\(per iteration\):\s+([0-9.]+) us;"),
        "cn2bn": means(t, r"cn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn2cn": means(t, r"bn2cnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "llr2bit": means(t, r"llr2bit:\s+([0-9.]+) us;"),
        "llrOut": means(t, r"llrRes2llrOut:\s+([0-9.]+) us;"),
    }
    print(f"=== {tag} decode={dec:.1f} us ===" if dec else f"=== {tag} ===")
    accounted = 0.0
    for name, per in stages.items():
        if per is None:
            continue
        # per-iteration stages × assumed iterations; one-shot stages once
        mult = 1 if name in ("llr2bit", "llrOut") else iters_assumed
        # cnPc often fewer samples (early exit) — still report per-call × iters for budget
        total = per * mult
        accounted += total
        pct = 100.0 * total / dec if dec else 0
        print(f"  {name:8s}  {per:7.2f} us ×{mult} = {total:7.1f} us  ({pct:5.1f}%)")
    if dec:
        print(f"  accounted≈{accounted:.1f}  residual≈{dec - accounted:.1f}  ({100*(dec-accounted)/dec:.1f}%)")

if __name__ == "__main__":
    for tag, p in [("X100", "/tmp/x100_vsm.txt"), ("A100", "/tmp/a100_vsm.txt")]:
        if pathlib.Path(p).exists():
            analyze(p, tag)
        else:
            print(f"missing {p}")
