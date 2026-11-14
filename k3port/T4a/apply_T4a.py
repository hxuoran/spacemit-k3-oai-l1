#!/usr/bin/env python3
"""Hook crc24a/b/c and crc16 in crc_byte.c to the Zbc implementations.

Idempotent. Default path is the tree on k3. Does not run during the offline
step. Refuses the read-only reference checkout on HXTJThinkPad.

K3_CRC_CLMUL defaults to 1 when __riscv_zbc is defined, so a build of this
file with zbc in -march actually calls the new code. -DK3_CRC_CLMUL=0 keeps
the original byte tables. The original bodies stay in the file.
"""
import os
import shutil
import sys

MARK = "k3_crc_clmul"
MARCH_MARK = "k3_crc_clmul_march"
DEFAULT = "/opt/oai/openairinterface5g/openair1/PHY/CODING/crc_byte.c"
# Last -march on the command line replaces the compiler default. On k3
# (2026-11-14) that default includes V and does not include Zbc, so the
# __riscv_zbc guard in crc_byte.c stays false and the hooks compile out.
# This file must not be compiled with V: CRC runs on threads that may not
# have entered A100 yet.
MARCH = "-march=rv64gc_zba_zbb_zbc_zbs"
CMAKE_ANCHOR = "add_library(crc_byte OBJECT crc_byte.c)\n"
CMAKE_BLOCK = (
    "\n"
    "# k3 T4a: Zbc for this file only. Do not add V. — k3_crc_clmul_march\n"
    "if (CMAKE_SYSTEM_PROCESSOR STREQUAL \"riscv64\")\n"
    "  set_source_files_properties(crc_byte.c PROPERTIES COMPILE_OPTIONS \"%s\")\n"
    "endif()\n" % MARCH
)

INCLUDE_ANCHOR = '#include "coding_defs.h"\n'
INCLUDE_BLOCK = (
    "#if defined(__riscv_zbc)\n"
    "#ifndef K3_CRC_CLMUL\n"
    "#define K3_CRC_CLMUL 1\n"
    "#endif\n"
    "#if K3_CRC_CLMUL\n"
    '#include "crc_clmul_rv.h"\n'
    "#endif\n"
    "#endif\n"
)

HOOKS = [
    (
        "void crcTableInit (void)\n{\n",
        "#if defined(__riscv_zbc) && K3_CRC_CLMUL /* k3_crc_clmul */\n"
        "  k3_crc_clmul_init();\n"
        "#endif\n",
    ),
    (
        "uint32_t crc24a(unsigned char* inptr, int bitlen)\n{\n",
        "#if defined(__riscv_zbc) && K3_CRC_CLMUL /* k3_crc_clmul */\n"
        "  return crc24a_clmul(inptr, bitlen);\n"
        "#endif\n",
    ),
    (
        "uint32_t crc24b(unsigned char* inptr, int bitlen)\n{\n",
        "#if defined(__riscv_zbc) && K3_CRC_CLMUL /* k3_crc_clmul */\n"
        "  return crc24b_clmul(inptr, bitlen);\n"
        "#endif\n",
    ),
    (
        "uint32_t crc24c(unsigned char* inptr, int bitlen)\n{\n",
        "#if defined(__riscv_zbc) && K3_CRC_CLMUL /* k3_crc_clmul */\n"
        "  return crc24c_clmul(inptr, bitlen);\n"
        "#endif\n",
    ),
    (
        "uint32_t crc16(unsigned char* inptr, int bitlen)\n{\n",
        "#if defined(__riscv_zbc) && K3_CRC_CLMUL /* k3_crc_clmul */\n"
        "  return crc16_clmul(inptr, bitlen);\n"
        "#endif\n",
    ),
]


def patch_sources(path, header_src):
    with open(path, encoding="utf-8", newline="") as f:
        src = f.read()

    header_dst = os.path.join(os.path.dirname(os.path.abspath(path)), "crc_clmul_rv.h")
    if MARK in src:
        shutil.copy2(header_src, header_dst)
        print("already patched:", path, "(header refreshed)")
        return

    if src.count(INCLUDE_ANCHOR) != 1:
        sys.exit("include anchor not found exactly once; not patching")
    for anchor, _insert in HOOKS:
        n = src.count(anchor)
        if n != 1:
            sys.exit("anchor not found exactly once (%d); not patching: %s" % (n, anchor.split("\n", 1)[0]))

    out = src.replace(INCLUDE_ANCHOR, INCLUDE_ANCHOR + INCLUDE_BLOCK, 1)
    for anchor, insert in HOOKS:
        out = out.replace(anchor, anchor + insert, 1)
    if MARK not in out:
        sys.exit("internal error: marker missing after rewrite; not writing")

    bak = path + ".orig_k3"
    if not os.path.exists(bak):
        shutil.copy2(path, bak)
    shutil.copy2(header_src, header_dst)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    print("patched:", path, "(backup .orig_k3, header copied)")


def patch_cmake(coding_dir):
    cmake = os.path.join(coding_dir, "CMakeLists.txt")
    if not os.path.isfile(cmake):
        sys.exit("CMakeLists.txt not found: %s" % cmake)
    with open(cmake, encoding="utf-8", newline="") as f:
        text = f.read().replace("\r\n", "\n")
    if MARCH_MARK in text:
        print("already patched:", cmake)
        return
    if text.count(CMAKE_ANCHOR) != 1:
        sys.exit("cmake anchor not found exactly once; not patching %s" % cmake)
    bak = cmake + ".orig_k3"
    if not os.path.exists(bak):
        shutil.copy2(cmake, bak)
    out = text.replace(CMAKE_ANCHOR, CMAKE_ANCHOR + CMAKE_BLOCK, 1)
    with open(cmake, "w", encoding="utf-8", newline="\n") as f:
        f.write(out)
    print("patched:", cmake, "march", MARCH, "(backup .orig_k3)")


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT
    norm = path.replace("\\", "/")
    if "k3-oai-src" in norm:
        sys.exit("refusing to patch the read-only reference tree: %s" % path)

    here = os.path.dirname(os.path.abspath(__file__))
    header_src = os.path.join(here, "crc_clmul_rv.h")
    if not os.path.isfile(header_src):
        sys.exit("crc_clmul_rv.h not next to this script")

    patch_sources(path, header_src)
    patch_cmake(os.path.dirname(os.path.abspath(path)))


if __name__ == "__main__":
    main()
