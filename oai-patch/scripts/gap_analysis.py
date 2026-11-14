#!/usr/bin/env python3
"""Amdahl / rough RVV peak gap for current libldpc_spacemit (cnProc-only)."""
from __future__ import annotations

# Measured on k3 2026-11-12 (ldpctest BG1 K'=8448, 4 iters mean)
MEAS = {
    "simde_x100": dict(dec=2150.6, cn=101.5, c2b=27.2, b2c=24.5, iters=4.0, ghz=2.2, vlen=256),
    "rvv_x100": dict(dec=1879.8, cn=55.0, c2b=27.4, b2c=24.3, iters=4.0, ghz=2.2, vlen=256),
    "rvv_a100": dict(dec=5607.1, cn=49.3, c2b=43.7, b2c=58.7, iters=4.0, ghz=1.8, vlen=1024),
}


def main() -> None:
    print("=== 实测份额（k3）===")
    for name, m in MEAS.items():
        cn_tot = m["iters"] * m["cn"]
        other = m["dec"] - cn_tot
        print(
            f"{name:12s}  decode={m['dec']:.0f} us  "
            f"cnProc×iters={cn_tot:.0f} us ({100*cn_tot/m['dec']:.1f}%)  "
            f"rest≈{other:.0f} us ({100*other/m['dec']:.1f}%)"
        )

    base = MEAS["simde_x100"]
    cur = MEAS["rvv_x100"]
    a100 = MEAS["rvv_a100"]

    # Amdahl on X100: only cnProc was accelerated; rest unchanged (~same c2b/b2c)
    f = (base["iters"] * base["cn"]) / base["dec"]
    speedup_cn = base["cn"] / cur["cn"]
    s_inf = 1.0 / (1.0 - f)  # cnProc → 0
    s_now = base["dec"] / cur["dec"]
    s_if_cn_perfect = 1.0 / ((1.0 - f) + f / 1e9)

    print("\n=== Amdahl（相对 SIMDe@X100，只加速 cnProc）===")
    print(f"cnProc 原占比 f={100*f:.1f}%")
    print(f"cnProc 实测加速 {speedup_cn:.2f}× → 整段 decode {s_now:.2f}×")
    print(f"若 cnProc 耗时→0，整段上限 {s_inf:.2f}×（decode ≥ {base['dec']/s_inf:.0f} us）")
    print(f"距该上限：当前 {cur['dec']:.0f} us vs 极限 ~{base['dec']/s_inf:.0f} us，"
          f"还差约 {cur['dec'] - base['dec']/s_inf:.0f} us（相对极限慢 {(cur['dec']/(base['dec']/s_inf)-1)*100:.0f}%）")

    # Ideal cnProc if fully memory-bound on int8 traffic (order-of-magnitude)
    # BG1 R=1/3, Z=384: ~46 CN rows × Z elements; avg degree ~4–5 for BG1
    # 2-pass: ~2×degree loads + 1 store per CN-element ≈ ~10–12 B traffic / CN-el / BN avg
    # Use measured: assume DRAM/L2 can sustain ~8–16 GB/s per core (unknown; soft bound)
    print("\n=== A100 为何整段更差 ===")
    print(
        f"RVV@A100 cnProc {a100['cn']:.0f} us 已优于 X100 RVV {cur['cn']:.0f} us，"
        f"但 rest≈{a100['dec']-a100['iters']*a100['cn']:.0f} us "
        f"vs X100 rest≈{cur['dec']-cur['iters']*cur['cn']:.0f} us（SIMDe 尾部在慢核上放大）"
    )

    # If bn/mPass also got same relative speedup as cnProc on X100 (~1.85×),
    # and then moved to A100 with cn already at 49us — optimistic full-RVV X100:
    rest_x100 = cur["dec"] - cur["iters"] * cur["cn"]
    # rest includes c2b*iters + b2c + unprofiled bnProc/llr/...
    # Optimistic: vectorize rest to same 1.85× as cn on X100
    opt_x100 = cur["iters"] * cur["cn"] / 1.0 + rest_x100 / speedup_cn
    # More optimistic: rest also → RVV and scales with VL like cn (cn A100/X100 = 49/55)
    vl_gain = cur["cn"] / a100["cn"]
    # clock ratio A100/X100
    clk = a100["ghz"] / cur["ghz"]
    # Ideal A100 if ALL stages are RVV and scale like cnProc (vl gain vs X100 RVV) but * clock
    # cn already measured; scale rest by (vl_gain * clk) from X100 RVV rest — crude
    opt_a100 = a100["iters"] * a100["cn"] + rest_x100 / (speedup_cn * (a100["vlen"] / cur["vlen"]) * clk)
    # Even more optimistic floor: pure compute peak — VL=128, 1.8GHz, assume 1 int8 ALU op/cycle/lane
    # peak int8 ops/s = 128 * 1.8e9; cn min-sum ~ O(10) ops/BN-el; skip detailed, report qualitative

    print("\n=== 乐观上界（数量级，非承诺）===")
    print(f"X100 若 rest 也获 cn 同级 ~{speedup_cn:.2f}×：decode ≈ {opt_x100:.0f} us "
          f"（相对现 RVV@X100 再快 {cur['dec']/opt_x100:.2f}×，相对 SIMDe {base['dec']/opt_x100:.2f}×）")
    print(
        f"A100 若 rest 全面 RVV 且按 VLEN 比例吃满（粗估）：decode 或可到 ~{opt_a100:.0f} us 量级；"
        f"相对现在 A100 {a100['dec']:.0f} us 大约还有 {a100['dec']/max(opt_a100,1):.1f}× 空间"
    )
    print(
        "\n结论口径：只论已做的 cnProc，相对「cn 再无可压」大约还差 "
        f"{(cur['dec']/(base['dec']/s_inf)-1)*100:.0f}% 整段时间；"
        "相对「全热路径 RVV + 合理用 A100」，大约还差一个数量级到数倍（主要在 bnProc/mPass，不在 cn）。"
    )


if __name__ == "__main__":
    main()
