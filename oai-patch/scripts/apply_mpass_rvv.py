#!/usr/bin/env python3
"""Wire RVV circular memcpy into OAI nrLDPC_mPass.h."""
from __future__ import annotations

import shutil
import sys
from pathlib import Path

MARKER = "NR_LDPC_SPACEMIT_RVV mPass"


def die(msg: str) -> None:
    raise SystemExit(msg)


def main() -> None:
    if len(sys.argv) < 3:
        die(f"usage: {sys.argv[0]} <oai-root> <patch-root>")
    oai = Path(sys.argv[1]).resolve()
    patch = Path(sys.argv[2]).resolve()
    mp = oai / "openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_mPass.h"
    src = patch / "openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_mPass_rvv.h"
    if not mp.is_file() or not src.is_file():
        die("missing mPass.h or rvv header")

    dest = mp.parent / "nrLDPC_mPass_rvv.h"
    shutil.copy2(src, dest)
    print(f"installed {dest}")

    text = mp.read_text(encoding="utf-8", errors="replace")
    if MARKER in text:
        print(f"skip mPass dispatch (already patched): {mp}")
        return

    needle = '#include "nrLDPCdecoder_defs.h"\n'
    if needle not in text:
        die("mPass.h: missing nrLDPCdecoder_defs include")
    text = text.replace(
        needle,
        needle
        + "\n#if defined(NR_LDPC_SPACEMIT_RVV)\n"
        + '#include "nrLDPC_mPass_rvv.h"\n'
        + "#endif\n",
        1,
    )

    old_inv = """static inline void *nrLDPC_inv_circ_memcpy(int8_t *str1, const int8_t *str2, uint16_t Z, uint16_t cshift)
{
    uint16_t rem = Z - cshift;
    memcpy(str1+cshift, str2    , rem);
    memcpy(str1       , str2+rem, cshift);

    return(str1);
}
"""
    new_inv = """static inline void *nrLDPC_inv_circ_memcpy(int8_t *str1, const int8_t *str2, uint16_t Z, uint16_t cshift)
{
#if defined(NR_LDPC_SPACEMIT_RVV) /* """ + MARKER + """ */
    return nrLDPC_inv_circ_memcpy_rvv(str1, str2, Z, cshift);
#else
    uint16_t rem = Z - cshift;
    memcpy(str1+cshift, str2    , rem);
    memcpy(str1       , str2+rem, cshift);

    return(str1);
#endif
}
"""
    if old_inv not in text:
        die("mPass.h: inv_circ_memcpy body not found")
    text = text.replace(old_inv, new_inv, 1)

    old_circ = """static inline void *nrLDPC_circ_memcpy(int8_t *str1, const int8_t *str2, uint16_t Z, uint16_t cshift)
{
    uint16_t rem = Z - cshift;
    memcpy(str1     , str2+cshift, rem);
    memcpy(str1+rem , str2       , cshift);

    return(str1);
}
"""
    new_circ = """static inline void *nrLDPC_circ_memcpy(int8_t *str1, const int8_t *str2, uint16_t Z, uint16_t cshift)
{
#if defined(NR_LDPC_SPACEMIT_RVV) /* """ + MARKER + """ */
    return nrLDPC_circ_memcpy_rvv(str1, str2, Z, cshift);
#else
    uint16_t rem = Z - cshift;
    memcpy(str1     , str2+cshift, rem);
    memcpy(str1+rem , str2       , cshift);

    return(str1);
#endif
}
"""
    if old_circ not in text:
        die("mPass.h: circ_memcpy body not found")
    text = text.replace(old_circ, new_circ, 1)

    mp.write_text(text, encoding="utf-8")
    print(f"patched {mp}")


if __name__ == "__main__":
    main()
