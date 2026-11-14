#!/usr/bin/env python3
"""k3 (riscv64): fix bit packing in write_task_output() of the LDPC segment encoder.

Upstream packs each 32-bit chunk into the output with MMX intrinsics and relies on x86
semantics: _mm_srli_pi32(x, 32) == 0. SIMDe's portable MMX fallback on riscv64 is a plain
C shift, the hardware masks the count to 5 bits, so a count of 32 leaves x unchanged and
the chunk is OR-ed into the following word as well (measured on k3 2026-11-14,
survey/tests/mmx_shift_test.c). Every transport block then fails CRC in nr_ulsim/nr_dlsim.

On __riscv the MMX sequence is replaced by a 64-bit shift (count 0..31, well defined):
  word0 |= tmp << bit ; word1 |= tmp >> (32 - bit), with word1 unchanged when bit == 0.
Other architectures keep the upstream code. Idempotent; keeps a .orig_k3 backup.
"""
import re
import shutil
import sys

path = (
    sys.argv[1]
    if len(sys.argv) > 1
    else "/opt/oai/openairinterface5g/openair1/PHY/CODING/nrLDPC_coding/nrLDPC_coding_segment/nrLDPC_coding_segment_encoder.c"
)
MARK = "k3_or_bits32"
src = open(path, encoding="utf-8").read()
if MARK in src:
    print("already patched:", path)
    sys.exit(0)

helper = """
#if defined(__riscv)
/* k3: OR the 32 bits of v into the little-endian bit stream at p, starting at bit offset
 * bit (0..31). Replaces the MMX sequence below, whose SIMDe fallback does not return 0
 * for a 32-bit lane shifted by 32. */
static inline void k3_or_bits32(uint32_t *p, uint32_t v, uint32_t bit)
{
  uint64_t w = (uint64_t)v << bit;
  p[0] |= (uint32_t)w;
  p[1] |= (uint32_t)(w >> 32);
}
#endif
"""

anchor = "#include <openair2/UTIL/OPT/opt.h>\n"
if src.count(anchor) != 1:
    sys.exit("anchor include not found exactly once; file layout changed, not patching")

block = re.compile(
    r"(?P<ind>[ \t]*)__m64 tmp64 = _mm_set1_pi32\(tmp\);\n"
    r"(?:[ \t]*__m64 [^\n]*\n){3}"
    r"[ \t]*\*\(output_p \+ Eoffset2_byte\)\s*= _m_to_int\(tmp64b\);\n"
    r"[ \t]*\*\(output_p \+ Eoffset2_byte \+ 1\)\s*= _m_to_int\(_mm_srli_si64\(tmp64c, 32\)\);\n"
)
matches = list(block.finditer(src))
if len(matches) != 2:
    sys.exit("expected 2 MMX packing blocks in the generic branch, found %d; not patching" % len(matches))


def repl(m):
    ind = m.group("ind")
    return (
        "#if defined(__riscv) /* k3: see k3_or_bits32 */\n"
        + ind
        + "k3_or_bits32(output_p + Eoffset2_byte, (uint32_t)tmp, Eoffset2_bit);\n"
        + "#else\n"
        + m.group(0)
        + "#endif\n"
    )


out = block.sub(repl, src)
out = out.replace(anchor, anchor + helper, 1)
shutil.copy2(path, path + ".orig_k3")
open(path, "w", encoding="utf-8").write(out)
print("patched:", path, "(backup .orig_k3)")
