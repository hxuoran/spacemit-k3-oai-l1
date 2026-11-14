#!/bin/bash
# Recompile and run only the rotation self-test. Leaves the other two results.
# Does not set SPACEMIT_NO_HMP. Does not touch the OAI build.
exec </dev/null
set -u
cd "$(dirname "$0")"
export LC_ALL=C

OAI="${OAI:-/opt/oai/openairinterface5g}"
A100_PY="${A100_PY:-/opt/oai/k3_tests/a100_exec.py}"
CC="${CC:-gcc}"
COMMON="-O2 -ffunction-sections -fdata-sections -fno-strict-aliasing -Wall -Wno-unused-function -Wno-unused-variable"
RVV_ARCH="-march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc"
INC="-I$OAI -I$OAI/common -I$OAI/common/utils -I$OAI/openair1 -I$OAI/openair1/PHY -I$OAI/openair1/PHY/nr_phy_common/inc -I$OAI/openair1/PHY/MODULATION -I$OAI/openair1/PHY/TOOLS -I."

fail=""
note_fail() {
  if [ -z "$fail" ]; then
    fail="$1"
  else
    fail="$fail; $1"
  fi
}

if [ ! -f build/t3a_oai_stubs.o ]; then
  echo "SELFTEST T3a-rotation FAIL: missing build/t3a_oai_stubs.o"
  exit 1
fi

if ! "$CC" $COMMON $INC -DSLOT_FEP_PATH="\"$OAI/openair1/PHY/MODULATION/slot_fep_nr.c\"" -c ref_slot_fep.c -o build/ref_slot_fep.o >build/rot_ref.log 2>&1; then
  cat build/rot_ref.log
  note_fail "compile ref_slot_fep.c"
fi
if ! "$CC" $COMMON $RVV_ARCH $INC -c test_apply_nr_rotation_symbol_fftshifted_RX.c -o build/test_apply_nr_rotation_symbol_fftshifted_RX.o >build/rot_test.log 2>&1; then
  cat build/rot_test.log
  note_fail "compile rotation test"
fi
if [ -z "$fail" ]; then
  if ! "$CC" $RVV_ARCH -o build/test_apply_nr_rotation_symbol_fftshifted_RX \
      build/test_apply_nr_rotation_symbol_fftshifted_RX.o build/ref_slot_fep.o build/t3a_oai_stubs.o \
      -Wl,--gc-sections >build/test_apply_nr_rotation_symbol_fftshifted_RX.link 2>&1; then
    cat build/test_apply_nr_rotation_symbol_fftshifted_RX.link
    note_fail "link rotation"
  fi
fi

run_one() {
  local tag="$1"
  shift
  local out
  echo "---- $tag ----"
  if ! out=$("$@" 2>&1); then
    printf '%s\n' "$out"
    note_fail "$tag"
  else
    printf '%s\n' "$out"
  fi
}

if [ -z "$fail" ]; then
  run_one "X100 rotation" taskset -c 4-7 build/test_apply_nr_rotation_symbol_fftshifted_RX
  run_one "A100 rotation" python3 "$A100_PY" 8-11 build/test_apply_nr_rotation_symbol_fftshifted_RX
fi

if [ -n "$fail" ]; then
  echo "SELFTEST T3a-rotation FAIL: $fail"
  exit 1
fi
echo "SELFTEST T3a-rotation PASS"
exit 0
