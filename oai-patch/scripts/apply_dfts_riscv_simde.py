#!/usr/bin/env python3
"""Let OAI's x86 fixed-point DFT (openair1/PHY/TOOLS/oai_dfts.c) build on riscv64 through SIMDe.

Why: oai_dfts.c is wrapped in `#if defined(__x86_64__) || defined(__i386__)` and oai_dfts_neon.c in
an ARM guard, so on riscv64 libdfts.so is an empty module and every PHY simulator dies at start-up
with "undefined symbol: dft_implementation" (seen on k3, 2026-11-14).

What: widen the guard to __riscv and skip <immintrin.h> there (sse_intrin.h already pulls SIMDe with
native aliases on riscv). The file only uses SSE/AVX2 intrinsics, no inline asm.

This is the functional SIMDe baseline, not an optimised RVV DFT.

usage (on the board, k3): python3 apply_dfts_riscv_simde.py /opt/oai/openairinterface5g
Idempotent; keeps a one-time backup oai_dfts.c.orig_k3.
"""
import pathlib
import shutil
import sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "/opt/oai/openairinterface5g")
f = root / "openair1/PHY/TOOLS/oai_dfts.c"
src = f.read_text()

MARK = "/* k3: riscv64 via SIMDe */"
if MARK in src:
    print("already patched:", f)
    raise SystemExit(0)

old_guard = "#if defined(__x86_64__) || defined(__i386__)\n"
old_inc = "#include <immintrin.h>\n"
if src.count(old_guard) != 1 or src.count(old_inc) != 1:
    print("unexpected source layout, not patching:", f)
    raise SystemExit(1)

new_guard = "#if defined(__x86_64__) || defined(__i386__) || defined(__riscv) " + MARK + "\n"
new_inc = "#if !defined(__riscv)\n#include <immintrin.h>\n#endif\n"

bak = f.with_suffix(".c.orig_k3")
if not bak.exists():
    shutil.copy2(f, bak)
f.write_text(src.replace(old_guard, new_guard).replace(old_inc, new_inc))
print("patched:", f, "backup:", bak)
