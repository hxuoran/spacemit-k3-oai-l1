#!/usr/bin/env python3
"""Add the riscv64 CMake target dfts_spacemit (libdfts_spacemit.so).

Idempotent. Does not run the build. Anchor missing -> exit without editing.
Keeps CMakeLists.txt.orig_k3 the first time the cmake file is changed.
Refreshes openair1/PHY/TOOLS/dfts_spacemit.c from this directory on every run.

usage (on k3, not during the offline pass):
  python3 apply_T2a.py /opt/oai/openairinterface5g
"""
import shutil
import sys
from pathlib import Path

MARK = "k3_dfts_spacemit"
ANCHOR = "add_dependencies(PHY_COMMON dfts)\n"
BLOCK = """
# k3 T2a: FFTW single-precision DFT backend, loaded as libdfts_spacemit.so — k3_dfts_spacemit
if (CMAKE_SYSTEM_PROCESSOR STREQUAL "riscv64")
  add_library(dfts_spacemit MODULE ${OPENAIR1_DIR}/PHY/TOOLS/dfts_spacemit.c)
  set_target_properties(dfts_spacemit PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
  target_compile_options(dfts_spacemit PRIVATE
    -O2
    -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc
    -ffp-contract=off)
  find_library(DFTS_SPACEMIT_FFTW3F fftw3f)
  if (NOT DFTS_SPACEMIT_FFTW3F)
    message(FATAL_ERROR "k3_dfts_spacemit: libfftw3f not found")
  endif()
  target_link_libraries(dfts_spacemit PRIVATE m ${DFTS_SPACEMIT_FFTW3F})
  add_dependencies(PHY_COMMON dfts_spacemit)
endif()
"""


def die(msg):
    sys.exit(msg)


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else "/opt/oai/openairinterface5g")
    cmake = root / "CMakeLists.txt"
    src = Path(__file__).resolve().parent / "dfts_spacemit.c"
    dest = root / "openair1" / "PHY" / "TOOLS" / "dfts_spacemit.c"
    if not cmake.is_file():
        die("cmake file not found: %s" % cmake)
    if not src.is_file():
        die("dfts_spacemit.c not next to this script: %s" % src)
    if not dest.parent.is_dir():
        die("OAI PHY/TOOLS directory missing: %s" % dest.parent)

    with cmake.open("r", encoding="utf-8", newline="\n") as fh:
        text = fh.read()
    if MARK in text:
        shutil.copy2(src, dest)
        print("already patched:", cmake, "; source refreshed:", dest)
        return

    if text.count(ANCHOR) != 1:
        die("anchor %r not found exactly once in %s; not patching" % (ANCHOR.strip(), cmake))

    bak = Path(str(cmake) + ".orig_k3")
    if not bak.exists():
        shutil.copy2(cmake, bak)
    shutil.copy2(src, dest)
    out = text.replace(ANCHOR, ANCHOR + BLOCK, 1)
    with cmake.open("w", encoding="utf-8", newline="\n") as fh:
        fh.write(out)
    print("patched:", cmake, "backup:", bak, "source:", dest)


if __name__ == "__main__":
    main()
