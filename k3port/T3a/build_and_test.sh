#!/bin/bash
exec </dev/null
# k3 上编译并运行 T3a 自测。
# 参照实现不加 -march，用编译器默认架构。k3 的 gcc 15.2 默认就带 V
# （2026-11-14 实测），和 nr_ulsim 的主构建是同一条路径。
# 不要改成 -march=rv64gc：那会把参照编成另一份二进制。
# RVV 源用 rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc。不定义 K3_RVV_FRONTEND。
set -u
cd "$(dirname "$0")"
export SPACEMIT_NO_HMP=1

OAI="${OAI:-/opt/oai/openairinterface5g}"
A100_PY="${A100_PY:-/opt/oai/k3_tests/a100_exec.py}"
CC="${CC:-gcc}"
rm -rf build
mkdir -p build
fail=""

if [ ! -d "$OAI/openair1" ]; then
  echo "SELFTEST T3a FAIL: OAI tree not found at $OAI"
  exit 1
fi

COMMON="-O2 -ffunction-sections -fdata-sections -fno-strict-aliasing -Wall -Wno-unused-function -Wno-unused-variable"
RVV_ARCH="-march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc"
echo "reference_march=compiler default"
"$CC" -Q --help=target 2>/dev/null | grep -E 'march=|mtune=' | head -n 4 || true
INC="-I$OAI -I$OAI/common -I$OAI/common/utils -I$OAI/openair1 -I$OAI/openair1/PHY -I$OAI/openair1/PHY/nr_phy_common/inc -I$OAI/openair1/PHY/MODULATION -I$OAI/openair1/PHY/TOOLS -I."

compile() {
  local log="$1"
  shift
  if ! "$CC" "$@" >"$log" 2>&1; then
    echo "---- $log ----"
    cat "$log"
    return 1
  fi
  return 0
}

note_fail() {
  if [ -z "$fail" ]; then
    fail="$1"
  else
    fail="$fail; $1"
  fi
}

echo "compile stubs and reference objects (compiler default march)"
if ! compile build/stubs.log $COMMON $INC -c t3a_oai_stubs.c -o build/t3a_oai_stubs.o; then
  note_fail "compile t3a_oai_stubs.c"
fi
if ! compile build/cc_ref.log $COMMON $INC -c "$OAI/openair1/PHY/nr_phy_common/src/nr_channel_compensation.c" -o build/nr_channel_compensation.o; then
  note_fail "compile nr_channel_compensation.c"
fi
if ! compile build/llr_ref.log $COMMON $INC -c "$OAI/openair1/PHY/nr_phy_common/src/nr_compute_llr.c" -o build/nr_compute_llr.o; then
  note_fail "compile nr_compute_llr.c"
fi
if ! compile build/rot_ref.log $COMMON $INC -DSLOT_FEP_PATH="\"$OAI/openair1/PHY/MODULATION/slot_fep_nr.c\"" -c ref_slot_fep.c -o build/ref_slot_fep.o; then
  note_fail "compile ref_slot_fep.c"
fi

echo "compile RVV tests"
if ! compile build/cc_test.log $COMMON $RVV_ARCH $INC -c test_nr_channel_compensation.c -o build/test_nr_channel_compensation.o; then
  note_fail "compile test_nr_channel_compensation.c"
fi
if ! compile build/llr_test.log $COMMON $RVV_ARCH $INC -c test_nr_16qam_llr.c -o build/test_nr_16qam_llr.o; then
  note_fail "compile test_nr_16qam_llr.c"
fi
if ! compile build/rot_test.log $COMMON $RVV_ARCH $INC -c test_apply_nr_rotation_symbol_fftshifted_RX.c -o build/test_apply_nr_rotation_symbol_fftshifted_RX.o; then
  note_fail "compile test_apply_nr_rotation.c"
fi

link_one() {
  local name="$1"
  shift
  if ! "$CC" $RVV_ARCH -o "build/$name" "$@" -Wl,--gc-sections >"build/${name}.link" 2>&1; then
    echo "---- build/${name}.link ----"
    cat "build/${name}.link"
    note_fail "link $name"
    return 1
  fi
  return 0
}

if [ -f build/test_nr_channel_compensation.o ] && [ -f build/nr_channel_compensation.o ] && [ -f build/t3a_oai_stubs.o ]; then
  link_one test_nr_channel_compensation build/test_nr_channel_compensation.o build/nr_channel_compensation.o build/t3a_oai_stubs.o
fi
if [ -f build/test_nr_16qam_llr.o ] && [ -f build/nr_compute_llr.o ] && [ -f build/t3a_oai_stubs.o ]; then
  link_one test_nr_16qam_llr build/test_nr_16qam_llr.o build/nr_compute_llr.o build/t3a_oai_stubs.o
fi
if [ -f build/test_apply_nr_rotation_symbol_fftshifted_RX.o ] && [ -f build/ref_slot_fep.o ] && [ -f build/t3a_oai_stubs.o ]; then
  link_one test_apply_nr_rotation_symbol_fftshifted_RX build/test_apply_nr_rotation_symbol_fftshifted_RX.o build/ref_slot_fep.o build/t3a_oai_stubs.o
fi

run_both() {
  local name="$1"
  local bin="build/$name"
  local out
  if [ ! -x "$bin" ]; then
    note_fail "missing $name"
    return
  fi
  echo "---- X100 $name ----"
  if ! out=$(taskset -c 4-7 "$bin" 2>&1); then
    printf '%s\n' "$out"
    note_fail "X100 $name"
  else
    printf '%s\n' "$out"
  fi
  echo "---- A100 $name ----"
  if ! out=$(python3 "$A100_PY" 8-11 "$bin" 2>&1); then
    printf '%s\n' "$out"
    note_fail "A100 $name"
  else
    printf '%s\n' "$out"
  fi
}

run_both test_nr_channel_compensation
run_both test_nr_16qam_llr
run_both test_apply_nr_rotation_symbol_fftshifted_RX

if [ -n "$fail" ]; then
  echo "SELFTEST T3a FAIL: $fail"
  exit 1
fi
echo "SELFTEST T3a PASS"
exit 0
