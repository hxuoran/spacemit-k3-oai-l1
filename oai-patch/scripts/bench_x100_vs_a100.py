#!/usr/bin/env python3
"""Independent X100 vs A100 comparison on SpacemiT K3 (same .so, same argv)."""
from __future__ import annotations

import os
import pathlib
import re
import statistics as st
import subprocess
import sys
import time

BUILD = "/opt/oai/openairinterface5g/cmake_targets/ran_build/build"
OUTDIR = pathlib.Path("/tmp/k3_x100_a100_cmp")
COMMON = [
    "./ldpctest", "-v", "_spacemit", "-n", "40", "-s", "0", "-S", "1",
    "-t", "0.2", "-l", "8448", "-r", "1", "-d", "3", "-i", "5",
]
HIGH_SNR = [
    "./ldpctest", "-v", "_spacemit", "-n", "40", "-s", "2.8", "-S", "1",
    "-t", "0.2", "-l", "8448", "-r", "1", "-d", "3", "-i", "5",
]
ITERS = 6  # OAI -i 5 → up to 6 CN updates


def mean_re(text: str, pat: str):
    vals = [float(x) for x in re.findall(pat, text)]
    return st.mean(vals) if vals else None


def parse_timing(text: str) -> dict:
    return {
        "decode": mean_re(text, r"Decoding time mean:\s+([0-9.]+) us"),
        "cn": mean_re(text, r"cnProc \(per iteration\):\s+([0-9.]+) us;"),
        "cnPc": mean_re(text, r"cnProcPc \(per iteration\):\s+([0-9.]+) us;"),
        "bn": mean_re(text, r"bnProc \(per iteration\):\s+([0-9.]+) us;"),
        "bnPc": mean_re(text, r"bnProcPc\(per iteration\):\s+([0-9.]+) us;"),
        "cn2bn": mean_re(text, r"cn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn2cn": mean_re(text, r"bn2cnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "llr2bit": mean_re(text, r"llr2bit:\s+([0-9.]+) us;"),
        "llrOut": mean_re(text, r"llrRes2llrOut:\s+([0-9.]+) us;"),
    }


def parse_bler(text: str):
    return [(float(s), float(b)) for s, b in re.findall(r"SNR ([0-9.]+), BLER ([0-9.]+)", text)]


def ensure_vlen_probe():
    pathlib.Path("/tmp/vlen_probe.c").write_text(
        '#include <stdio.h>\n#include <riscv_vector.h>\n'
        'int main(void){ printf("%zu\\n", __riscv_vsetvlmax_e8m1()); return 0; }\n'
    )
    subprocess.check_call(
        ["gcc", "-O2", "-march=rv64gcv", "-o", "/tmp/vlen_probe", "/tmp/vlen_probe.c"]
    )


def vlmax_x100() -> int:
    return int(subprocess.check_output(["taskset", "-c", "0", "/tmp/vlen_probe"], text=True).strip())


def vlmax_a100() -> int:
    return int(
        subprocess.check_output(
            [
                sys.executable,
                "-c",
                "import os,pathlib,subprocess;"
                "pathlib.Path('/proc/set_ai_thread').write_text(str(os.getpid()));"
                "print(subprocess.check_output(['taskset','-c','8','/tmp/vlen_probe'], text=True).strip())",
            ],
            text=True,
        ).strip()
    )


def run_x100(cmd, logpath: pathlib.Path) -> str:
    env = os.environ.copy()
    env["SPACEMIT_NO_HMP"] = "1"
    with logpath.open("w") as f:
        f.write(f"# cluster=X100 cpus=0-7 SPACEMIT_NO_HMP=1\n# {' '.join(cmd)}\n")
        f.flush()
        rc = subprocess.run(
            ["taskset", "-c", "0-7", *cmd],
            cwd=BUILD, env=env, stdout=f, stderr=subprocess.STDOUT,
        ).returncode
    if rc:
        raise SystemExit(f"X100 rc={rc} log={logpath}")
    return logpath.read_text(errors="replace")


def run_a100(cmd, logpath: pathlib.Path) -> str:
    pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
    allowed = (
        open("/proc/self/status").read().split("Cpus_allowed_list:")[1].splitlines()[0].strip()
    )
    with logpath.open("w") as f:
        f.write(f"# cluster=A100 cpus=8-15 HMP allowed={allowed}\n# {' '.join(cmd)}\n")
        f.flush()
        rc = subprocess.run(
            ["taskset", "-c", "8-15", *cmd],
            cwd=BUILD, stdout=f, stderr=subprocess.STDOUT,
        ).returncode
    if rc:
        raise SystemExit(f"A100 rc={rc} log={logpath}")
    return logpath.read_text(errors="replace")


def ratio(a, x):
    if a is None or x is None or x == 0:
        return "—"
    return f"{a / x:.3f}×"


def fmt(x):
    return "—" if x is None else f"{x:.2f}"


def main():
    OUTDIR.mkdir(parents=True, exist_ok=True)
    ensure_vlen_probe()

    print("=== 1) Independent VLMAX probe ===")
    vx = vlmax_x100()
    print(f"X100 e8m1 VLMAX={vx}  (~VLEN {vx * 8} bit)")
    va = vlmax_a100()
    print(f"A100 e8m1 VLMAX={va}  (~VLEN {va * 8} bit)")

    print("\n=== 2) X100 timing (alone) ===")
    tx = run_x100(COMMON, OUTDIR / "x100_timing.txt")
    px = parse_timing(tx)
    print(f"X100 decode={fmt(px['decode'])} us")

    print("\n=== 3) X100 high-SNR BLER (alone) ===")
    hx = run_x100(HIGH_SNR, OUTDIR / "x100_bler.txt")
    bx = parse_bler(hx)

    print("\n=== 4) A100 timing (alone, HMP) ===")
    ta = run_a100(COMMON, OUTDIR / "a100_timing.txt")
    pa = parse_timing(ta)
    print(f"A100 decode={fmt(pa['decode'])} us")

    print("\n=== 5) A100 high-SNR BLER (alone) ===")
    ha = run_a100(HIGH_SNR, OUTDIR / "a100_bler.txt")
    ba = parse_bler(ha)

    print("\n======== COMPARISON TABLE ========")
    print(f"machine=k3  so=libldpc_spacemit  n=40  K'=8448  BG1 R1/3  i=5")
    print(f"when={time.strftime('%Y-%m-%d %H:%M:%S')}")
    print("")
    print("| metric | X100 | A100 | A100/X100 |")
    print("|---|---:|---:|---:|")
    print(f"| e8m1 VLMAX (B) | {vx} | {va} | {ratio(va, vx)} |")
    print(f"| ~VLEN (bit) | {vx * 8} | {va * 8} | {ratio(va * 8, vx * 8)} |")
    rows = [
        ("decode mean (µs)", "decode"),
        ("cn /iter (µs)", "cn"),
        ("bnPc /iter (µs)", "bnPc"),
        ("bn /iter (µs)", "bn"),
        ("cn2bn /iter (µs)", "cn2bn"),
        ("bn2cn /iter (µs)", "bn2cn"),
        ("mPass cn2bn+bn2cn /iter", None),
        ("llr2bit (µs)", "llr2bit"),
        ("llrOut (µs)", "llrOut"),
    ]
    for label, key in rows:
        if key is None:
            xs = (px["cn2bn"] or 0) + (px["bn2cn"] or 0)
            as_ = (pa["cn2bn"] or 0) + (pa["bn2cn"] or 0)
            print(f"| {label} | {xs:.2f} | {as_:.2f} | {ratio(as_, xs)} |")
        else:
            print(f"| {label} | {fmt(px[key])} | {fmt(pa[key])} | {ratio(pa[key], px[key])} |")

    print("")
    print(f"| stage budget ×{ITERS} | X100 µs | A100 µs | % of decode X | % of decode A |")
    print("|---|---:|---:|---:|---:|")
    for key, mult in [
        ("cn", ITERS), ("bnPc", ITERS), ("bn", ITERS),
        ("cn2bn", ITERS), ("bn2cn", ITERS), ("llr2bit", 1), ("llrOut", 1),
    ]:
        xt = (px[key] or 0) * mult
        at = (pa[key] or 0) * mult
        print(
            f"| {key}×{mult} | {xt:.1f} | {at:.1f} | "
            f"{100 * xt / px['decode']:.1f}% | {100 * at / pa['decode']:.1f}% |"
        )

    print("")
    print("| SNR | X100 BLER | A100 BLER |")
    print("|---:|---:|---:|")
    dx = dict(bx)
    da = dict(ba)
    for snr in sorted(set(dx) | set(da)):
        print(f"| {snr:.1f} | {dx.get(snr, float('nan')):.4f} | {da.get(snr, float('nan')):.4f} |")

    # markdown report for sync later
    report = []
    report.append("# K3 independent X100 vs A100\n\n")
    report.append(f"- host time: {time.strftime('%Y-%m-%d %H:%M:%S %z')}\n")
    report.append(f"- build: `{BUILD}`\n")
    report.append(f"- argv timing: `{' '.join(COMMON)}`\n")
    report.append(f"- argv BLER: `{' '.join(HIGH_SNR)}`\n\n")
    report.append("| metric | X100 | A100 | A100/X100 |\n|---|---:|---:|---:|\n")
    report.append(f"| e8m1 VLMAX | {vx} | {va} | {ratio(va, vx)} |\n")
    report.append(f"| decode µs | {fmt(px['decode'])} | {fmt(pa['decode'])} | {ratio(pa['decode'], px['decode'])} |\n")
    for key in ["cn", "bnPc", "bn", "cn2bn", "bn2cn", "llr2bit"]:
        report.append(
            f"| {key} | {fmt(px[key])} | {fmt(pa[key])} | {ratio(pa[key], px[key])} |\n"
        )
    report.append("\n## BLER\n\n| SNR | X100 | A100 |\n|---:|---:|---:|\n")
    for snr in sorted(set(dx) | set(da)):
        report.append(f"| {snr:.1f} | {dx.get(snr, float('nan')):.4f} | {da.get(snr, float('nan')):.4f} |\n")
    (OUTDIR / "COMPARE.md").write_text("".join(report))
    print(f"\nWrote {OUTDIR / 'COMPARE.md'}")
    print("DONE")


if __name__ == "__main__":
    main()
