#!/bin/bash
# Read-only check of the distro SIMDe headers on k3.
# Writes /opt/oai/k3_port/T1/simde_rvv.txt. Does not modify /usr or the OAI tree.
# Preprocessor dumps use /usr/bin/cc -dM -E and do not leave an object file.
exec </dev/null
export LC_ALL=C

T1=/opt/oai/k3_port/T1
OUT=$T1/simde_rvv.txt
SIMDE=/usr/include/simde

if [[ "$(hostname)" != "k3" ]]; then
  echo "check_simde_rvv.sh: hostname=$(hostname) expected k3" >&2
  exit 1
fi
mkdir -p "$T1"
tmp=$T1/simde_rvv.txt.tmp
trap 'rm -f "$tmp"' EXIT

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: check_simde_rvv.sh"
  echo "# read-only. Headers under ${SIMDE}. No packages installed."
  if command -v dpkg-query >/dev/null 2>&1; then
    echo "### dpkg"
    dpkg-query -W -f='${Package} ${Version}\n' libsimde-dev simde 2>/dev/null || true
  else
    echo "### dpkg-query not found"
  fi
  echo "### header paths"
  for f in "$SIMDE/simde-common.h" "$SIMDE/simde-arch.h" "$SIMDE/simde-features.h"; do
    if [[ -f "$f" ]]; then
      echo "present $f"
    else
      echo "MISSING $f"
    fi
  done
  if [[ -d "$SIMDE/riscv" ]]; then
    echo "### directory simde/riscv"
    find "$SIMDE/riscv" -type f | sort
  else
    echo "### directory simde/riscv MISSING"
  fi

  echo "### matching lines: simde-common.h simde-arch.h simde-features.h"
  if [[ -f "$SIMDE/simde-arch.h" || -f "$SIMDE/simde-features.h" || -f "$SIMDE/simde-common.h" ]]; then
    grep -n -E 'SIMDE_VERSION|RISCV|riscv|RVV|__riscv' \
      "$SIMDE/simde-common.h" "$SIMDE/simde-arch.h" "$SIMDE/simde-features.h" 2>/dev/null || true
  fi

  echo "### files mentioning an RVV arch macro or riscv_vector.h"
  if [[ -d "$SIMDE" ]]; then
    grep -R -l -E 'SIMDE_ARCH_RISCV_V|SIMDE_RISCV_V|__riscv_vector|riscv_vector\.h' "$SIMDE" 2>/dev/null | sort || true
    echo -n "file_count="
    grep -R -l -E 'SIMDE_ARCH_RISCV_V|SIMDE_RISCV_V|__riscv_vector|riscv_vector\.h' "$SIMDE" 2>/dev/null | wc -l
  else
    echo "SIMDE include dir missing"
  fi

  echo "### one OAI file, not a tree walk: openair1/PHY/sse_intrin.h"
  oai_hdr=/opt/oai/openairinterface5g/openair1/PHY/sse_intrin.h
  if [[ -f "$oai_hdr" ]]; then
    grep -n -E 'SIMDE_ENABLE_NATIVE_ALIASES|simde/' "$oai_hdr" | head -n 40 || true
  else
    echo "MISSING $oai_hdr"
  fi

  dump_one() {
    local tag=$1
    shift
    echo "### preprocessor ${tag}"
    echo "### cc_flags: $*"
    if [[ ! -x /usr/bin/cc ]]; then
      echo "SUMMARY ${tag} preprocessor=unknown /usr/bin/cc missing"
      return
    fi
    local out rc filtered
    out=$(printf '%s\n' \
      '#include <simde/simde-common.h>' \
      '#include <simde/simde-arch.h>' \
      '#include <simde/simde-features.h>' \
      | /usr/bin/cc "$@" -dM -E -x c - 2>&1)
    rc=$?
    echo "cc_exit=${rc}"
    filtered=$(printf '%s\n' "$out" | grep -E 'SIMDE_VERSION|SIMDE_ARCH_RISCV|SIMDE_RISCV|__riscv|SIMDE_X86_[A-Z0-9_]*NATIVE|SIMDE_NATURAL_VECTOR|SIMDE_ARCH_X86|error:|fatal error|warning:' || true)
    if [[ -n "$filtered" ]]; then
      printf '%s\n' "$filtered"
    else
      echo "(no matching macros)"
    fi
    if printf '%s\n' "$filtered" | grep -q 'SIMDE_ARCH_RISCV_V'; then
      echo "SUMMARY ${tag} SIMDE_ARCH_RISCV_V=defined"
    else
      echo "SUMMARY ${tag} SIMDE_ARCH_RISCV_V=not_defined"
    fi
    if printf '%s\n' "$filtered" | grep -q 'SIMDE_X86_.*NATIVE'; then
      echo "SUMMARY ${tag} x86_native_macros=present"
      printf '%s\n' "$filtered" | grep 'SIMDE_X86_.*NATIVE' || true
    else
      echo "SUMMARY ${tag} x86_native_macros=absent"
    fi
  }

  # nomarch is a control, not a T1 build variant.
  dump_one nomarch
  dump_one vec_o2 -O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc
  dump_one vec_o3 -O3 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc
  dump_one vec256_o3 -O3 -march=rv64gcv_zvl256b_zba_zbb_zbc_zbs_zvbb_zvbc -mrvv-vector-bits=zvl

  echo "### how to read this"
  echo "SIMDE_ARCH_RISCV_V defined means the header's arch detect is on under that -march."
  echo "It does not by itself mean each x86 intrinsic has an RVV body."
  echo "The file list above is the set of headers that mention an RVV macro."
  echo "x86_native_macros absent means this dump did not define SIMDE_X86_*_NATIVE."
  echo "OAI turns those on in CMakeLists.txt only on the x86_64 branch of the offline tree."
} > "$tmp"

mv -f "$tmp" "$OUT"
trap - EXIT
sync
echo "wrote $OUT"
exit 0
