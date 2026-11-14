#!/usr/bin/env python3
"""把 T3a 的三个 RVV 头接进 OAI。幂等。离线阶段不执行。

宏是 K3_RVV_FRONTEND 并且 __riscv_v。k3 的 gcc 默认已经定义 __riscv_v，
但没有定义 K3_RVV_FRONTEND，所以补丁打进去之后原实现仍在 #else 里。
本脚本不改 cmake，不加 -march。启用时只加 -DK3_RVV_FRONTEND。

用法: apply_T3a.py [OAI 根目录]
默认 /opt/oai/openairinterface5g。锚点不是恰好一处就退出，不改文件。
.bak 不覆盖已有的 .orig_k3。
"""
import os
import shutil
import sys

MARK = "K3_RVV_FRONTEND"
ROOT = sys.argv[1] if len(sys.argv) > 1 else "/opt/oai/openairinterface5g"
HERE = os.path.dirname(os.path.abspath(__file__))

COPIES = (
    ("k3_q15_rvv.h", "openair1/PHY/nr_phy_common/src/k3_q15_rvv.h"),
    ("k3_q15_rvv.h", "openair1/PHY/MODULATION/k3_q15_rvv.h"),
    ("nr_channel_compensation_rvv.h", "openair1/PHY/nr_phy_common/src/nr_channel_compensation_rvv.h"),
    ("nr_16qam_llr_rvv.h", "openair1/PHY/nr_phy_common/src/nr_16qam_llr_rvv.h"),
    (
        "apply_nr_rotation_symbol_fftshifted_RX_rvv.h",
        "openair1/PHY/MODULATION/apply_nr_rotation_symbol_fftshifted_RX_rvv.h",
    ),
)

GUARD = "#if defined(K3_RVV_FRONTEND) && defined(__riscv_v)\n"
ENDIF = "#endif /* K3_RVV_FRONTEND */\n"


def die(msg):
    sys.exit(msg)


def read(path):
    with open(path, encoding="utf-8", newline="") as f:
        return f.read()


def write(path, text):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def once(src, anchor, what):
    n = src.count(anchor)
    if n != 1:
        die("%s: expected 1 occurrence, found %d; not patching" % (what, n))


def backup(path):
    bak = path + ".orig_k3"
    if not os.path.exists(bak):
        shutil.copy2(path, bak)


def insert_include(src, anchor, header):
    once(src, anchor, "include " + header)
    block = GUARD + '#include "%s"\n' % header + ENDIF
    return src.replace(anchor, anchor + block, 1)


def wrap_after(src, anchor, call, what):
    once(src, anchor, what)
    return src.replace(anchor, anchor + GUARD + call + "  return;\n#else\n", 1)


def channel(src):
    src = insert_include(src, "#include <simde/x86/avx2.h>\n", "nr_channel_compensation_rvv.h")
    # 只锚到函数体的左大括号。#ifndef USE_128BIT 留在 #else 里面。
    body = "uint32_t output_shift)\n{\n"
    call = (
        "  nr_channel_compensation_rvv(buffer_length,\n"
        "                             pdsch_buf_size_max,\n"
        "                             nb_rx_ant,\n"
        "                             nb_layers,\n"
        "                             rxFext,\n"
        "                             chFext,\n"
        "                             ch_maga,\n"
        "                             ch_magb,\n"
        "                             ch_magc,\n"
        "                             rxComp,\n"
        "                             rho,\n"
        "                             cpe,\n"
        "                             mod_order,\n"
        "                             symbol,\n"
        "                             output_shift);\n"
    )
    src = wrap_after(src, body, call, "nr_channel_compensation open")
    if src.endswith("\n}\n"):
        src = src[:-2] + ENDIF + "}\n"
    elif src.endswith("\n}"):
        src = src[:-1] + ENDIF + "}"
    else:
        die("nr_channel_compensation.c does not end with the function brace; not patching")
    return src


def llr(src):
    src = insert_include(src, '#include "PHY/TOOLS/tools_defs.h"\n', "nr_16qam_llr_rvv.h")
    opener = (
        "void nr_16qam_llr(const c16_t *rxdataF_comp, const c16_t *ch_mag_in, int16_t *llr, uint32_t nb_re)\n{\n"
    )
    call = "  nr_16qam_llr_rvv(rxdataF_comp, ch_mag_in, llr, nb_re);\n"
    src = wrap_after(src, opener, call, "nr_16qam_llr open")
    close = "}\n\nvoid nr_64qam_llr("
    once(src, close, "nr_16qam_llr close")
    return src.replace(close, ENDIF + close, 1)


def rotation(src):
    src = insert_include(src, "#include <common/utils/LOG/log.h>\n", "apply_nr_rotation_symbol_fftshifted_RX_rvv.h")
    opener = "{\n  const int symb_offset = (slot % slots_per_subframe) * symbols_per_slot;\n"
    once(src, opener, "apply_nr_rotation open")
    call = (
        "  apply_nr_rotation_symbol_fftshifted_RX_rvv(symbols_per_slot,\n"
        "                                             slots_per_subframe,\n"
        "                                             shift_rot,\n"
        "                                             rxdataF,\n"
        "                                             rot,\n"
        "                                             nb_rb,\n"
        "                                             slot,\n"
        "                                             symbol);\n"
    )
    src = src.replace(opener, "{\n" + GUARD + call + "  return;\n#else\n" + opener[2:], 1)
    close = "}\n\nvoid nr_ofdm_demod_and_rx_rotation("
    once(src, close, "apply_nr_rotation close")
    return src.replace(close, ENDIF + close, 1)


JOBS = (
    ("openair1/PHY/nr_phy_common/src/nr_channel_compensation.c", channel),
    ("openair1/PHY/nr_phy_common/src/nr_compute_llr.c", llr),
    ("openair1/PHY/MODULATION/slot_fep_nr.c", rotation),
)


def main():
    texts = []
    for rel, fn in JOBS:
        path = os.path.join(ROOT, rel)
        if not os.path.isfile(path):
            die("missing " + path)
        src = read(path)
        if MARK in src:
            texts.append(None)
            continue
        texts.append(fn(src))
    for name, rel in COPIES:
        src = os.path.join(HERE, name)
        dst = os.path.join(ROOT, rel)
        if not os.path.isfile(src):
            die("missing header " + src)
        if not os.path.isdir(os.path.dirname(dst)):
            die("missing directory " + os.path.dirname(dst))
        shutil.copy2(src, dst)
        print("header", rel)
    for (rel, _fn), new in zip(JOBS, texts):
        path = os.path.join(ROOT, rel)
        if new is None:
            print("already patched:", rel)
            continue
        backup(path)
        write(path, new)
        print("patched:", rel)
    return 0


if __name__ == "__main__":
    sys.exit(main())
