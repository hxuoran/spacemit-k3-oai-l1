#!/bin/bash
# On k3: patch crc_byte.c plus its -march, rebuild, prove the object contains
# clmul and no vsetvl, then run the regression twice (stock DFT, then
# libdfts_spacemit.so). Does not commit. Refuses to start while ninja, cmake,
# nr_ulsim or nr_dlsim is already running.
# Marker: /opt/oai/k3_port/T4a/INTEGRATE_DONE
exec </dev/null
export LC_ALL=C
export SPACEMIT_NO_HMP=1
ulimit -c 0

ROOT=/opt/oai/k3_port
OAI=/opt/oai/openairinterface5g
BUILD=$OAI/cmake_targets/ran_build/build
D=$ROOT/T4a
OUT=$D/integrate.out
MARK=$D/INTEGRATE_DONE
CRC=$OAI/openair1/PHY/CODING/crc_byte.c

rm -f "$MARK"
rc=0
{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: T4a/integrate_and_verify.sh"
  if [[ "$(hostname)" != "k3" ]]; then
    echo "not k3"
    rc=1
  elif pgrep -x ninja >/dev/null || pgrep -x cmake >/dev/null || pgrep -x nr_ulsim >/dev/null || pgrep -x nr_dlsim >/dev/null; then
    echo "BUSY: ninja, cmake, nr_ulsim or nr_dlsim is running. Not patching."
    rc=2
  else
    python3 "$D/apply_T4a.py" "$CRC" || rc=1
  fi
  if [[ "$rc" -eq 0 ]]; then
    echo "--- git"
    git -C "$OAI" status --porcelain
    git -C "$OAI" diff --stat
    echo "--- ninja nr_ulsim nr_dlsim"
    ninja -C "$BUILD" nr_ulsim nr_dlsim > "$D/ninja_integrate.log" 2>&1
    nrc=$?
    echo "ninja_rc=$nrc"
    tail -n 8 "$D/ninja_integrate.log"
    if [[ "$nrc" -ne 0 ]]; then
      rc=1
    fi
  fi
  if [[ "$rc" -eq 0 ]]; then
    obj=$(find "$BUILD/openair1/PHY/CODING" -name 'crc_byte.c.o' | head -n 1)
    echo "crc_obj=${obj:-missing}"
    if [[ -z "$obj" ]]; then
      rc=1
    else
      echo "--- flags line"
      grep -F 'crc_byte.c' "$BUILD/build.ninja" | grep -F -- '-march=rv64gc_zba_zbb_zbc_zbs' | head -n 1 | cut -c1-240
      clmul=$(objdump -d "$obj" | grep -c -E '[[:space:]]clmul' || true)
      vset=$(objdump -d "$obj" | grep -c -E '[[:space:]]vsetvl' || true)
      echo "clmul_insns=$clmul vsetvl_insns=$vset"
      if [[ "$clmul" -eq 0 ]]; then
        echo "FAIL: crc_byte.c.o has no clmul. The Zbc hooks were not compiled in."
        rc=1
      fi
      if [[ "$vset" -ne 0 ]]; then
        echo "FAIL: crc_byte.c.o contains vsetvl. This file must stay scalar."
        rc=1
      fi
    fi
  fi
  if [[ "$rc" -eq 0 ]]; then
    echo "--- verify stock dfts"
    bash "$ROOT/verify.sh" T4a --no-build
    v1=$?
    echo "verify_stock_rc=$v1"
    echo "--- verify libdfts_spacemit"
    env K3_DFTS_SUFFIX=_spacemit bash "$ROOT/verify.sh" T4a_dft --no-build
    v2=$?
    echo "verify_dft_rc=$v2"
    if [[ "$v1" -ne 0 || "$v2" -ne 0 ]]; then
      rc=1
    fi
  fi
  echo "# end $(date '+%F %T %Z') rc=$rc"
} > "$OUT" 2>&1

if [[ "$rc" -eq 0 ]]; then
  echo "INTEGRATE T4a PASS" > "$MARK"
else
  echo "INTEGRATE T4a FAIL rc=$rc" > "$MARK"
fi
sync
exit "$rc"
