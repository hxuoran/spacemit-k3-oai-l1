#!/usr/bin/env python3
"""Add RVV bnProc/bnProcPc dispatch to OAI nrLDPC_bnProc.h."""
from __future__ import annotations

import shutil
import sys
from pathlib import Path

MARKER = "NR_LDPC_SPACEMIT_RVV bnProc"


def die(msg: str) -> None:
    raise SystemExit(msg)


def main() -> None:
    if len(sys.argv) < 3:
        die(f"usage: {sys.argv[0]} <oai-root> <patch-root>")
    oai = Path(sys.argv[1]).resolve()
    patch = Path(sys.argv[2]).resolve()
    bn = oai / "openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_bnProc.h"
    src = patch / "openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_bnProc_rvv.h"
    if not bn.is_file() or not src.is_file():
        die("missing bnProc.h or rvv header")

    dest = bn.parent / "nrLDPC_bnProc_rvv.h"
    shutil.copy2(src, dest)
    print(f"installed {dest}")

    text = bn.read_text(encoding="utf-8", errors="replace")
    if MARKER in text:
        print(f"skip bnProc dispatch (already patched): {bn}")
        return

    needle_inc = '#include "PHY/sse_intrin.h"\n'
    if needle_inc not in text:
        die("bnProc.h: missing sse_intrin include")
    text = text.replace(
        needle_inc,
        needle_inc
        + "\n#if defined(NR_LDPC_SPACEMIT_RVV)\n"
        + '#include "nrLDPC_bnProc_rvv.h"\n'
        + "#endif\n",
        1,
    )

    old_pc = """static inline void nrLDPC_bnProcPc(t_nrLDPC_lut* p_lut, int8_t* bnProcBuf, int8_t* bnProcBufRes, int8_t* llrProcBuf, int8_t* llrRes, uint16_t Z)
{
    const uint8_t*  lut_numBnInBnGroups      = p_lut->numBnInBnGroups;
"""
    new_pc = """static inline void nrLDPC_bnProcPc(t_nrLDPC_lut* p_lut, int8_t* bnProcBuf, int8_t* bnProcBufRes, int8_t* llrProcBuf, int8_t* llrRes, uint16_t Z)
{
#if defined(NR_LDPC_SPACEMIT_RVV) /* """ + MARKER + """ */
    nrLDPC_bnProcPc_rvv(p_lut, bnProcBuf, bnProcBufRes, llrProcBuf, llrRes, Z);
    return;
#endif
    const uint8_t*  lut_numBnInBnGroups      = p_lut->numBnInBnGroups;
"""
    if old_pc not in text:
        die("bnProc.h: bnProcPc signature not found")
    text = text.replace(old_pc, new_pc, 1)

    old_bn = """static inline void nrLDPC_bnProc(t_nrLDPC_lut* p_lut, int8_t* bnProcBuf, int8_t* bnProcBufRes, int8_t* llrRes, uint16_t Z)
{
    const uint8_t*  lut_numBnInBnGroups      = p_lut->numBnInBnGroups;
"""
    new_bn = """static inline void nrLDPC_bnProc(t_nrLDPC_lut* p_lut, int8_t* bnProcBuf, int8_t* bnProcBufRes, int8_t* llrRes, uint16_t Z)
{
#if defined(NR_LDPC_SPACEMIT_RVV) /* """ + MARKER + """ */
    nrLDPC_bnProc_rvv(p_lut, bnProcBuf, bnProcBufRes, llrRes, Z);
    return;
#endif
    const uint8_t*  lut_numBnInBnGroups      = p_lut->numBnInBnGroups;
"""
    if old_bn not in text:
        die("bnProc.h: bnProc signature not found")
    text = text.replace(old_bn, new_bn, 1)

    bn.write_text(text, encoding="utf-8")
    print(f"patched {bn}")


if __name__ == "__main__":
    main()
