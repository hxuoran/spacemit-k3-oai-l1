#!/bin/bash
# T2a：在 k3 上编 libdfts_spacemit.so 并跑对比。会话机不要执行本脚本。
# 最后一行是 SELFTEST T2a PASS 或 SELFTEST T2a FAIL: ...
# 浮点对定点的误差只记在日志里，本脚本不设通过门限。
exec </dev/null
export LC_ALL=C
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
OUT=/opt/oai/k3_port/T2a
OAI=/opt/oai/openairinterface5g
REF="$OAI/cmake_targets/ran_build/build/libdfts.so"
SO="$OUT/libdfts_spacemit.so"
BIN="$OUT/test_dfts_compare"
CC=${CC:-gcc}
CFLAGS="-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc -std=gnu11 -ffp-contract=off"

fail() {
  echo "SELFTEST T2a FAIL: $*"
  exit 1
}

if [[ "$(hostname)" != "k3" ]]; then
  fail "hostname is $(hostname), this script runs on k3"
fi
if [[ ! -f "$HERE/dfts_spacemit.c" || ! -f "$HERE/test_dfts_compare.c" ]]; then
  fail "sources missing next to $HERE"
fi
if [[ ! -f "$REF" ]]; then
  fail "reference $REF missing"
fi
mkdir -p "$OUT"

echo "# compile machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cflags=$CFLAGS"
"$CC" $CFLAGS -fPIC -shared -o "$SO" "$HERE/dfts_spacemit.c" -lfftw3f -lm -pthread \
  || fail "compile libdfts_spacemit.so"
"$CC" $CFLAGS -rdynamic -o "$BIN" "$HERE/test_dfts_compare.c" -ldl -lm -pthread \
  || fail "compile test_dfts_compare"

if ! nm -D "$SO" | grep -w -q 'dft_implementation'; then
  fail "dft_implementation not exported"
fi
if ! nm -D "$SO" | grep -w -q 'idft_implementation'; then
  fail "idft_implementation not exported"
fi

run_one() {
  local tag=$1
  shift
  local log="$OUT/${tag}_compare.txt"
  {
    echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: $*"
    "$@"
  } >"$log" 2>&1
  local rc=$?
  echo "# ${tag} log=$log exit=$rc"
  if [[ $rc -ne 0 ]]; then
    fail "${tag} test_dfts_compare exit ${rc} (see ${log})"
  fi
}

export SPACEMIT_NO_HMP=1
run_one x100 taskset -c 4-7 "$BIN" "$REF" "$SO"
unset SPACEMIT_NO_HMP

if [[ ! -f /opt/oai/k3_tests/a100_exec.py ]]; then
  fail "a100_exec.py missing"
fi
run_one a100 python3 /opt/oai/k3_tests/a100_exec.py 8-11 "$BIN" "$REF" "$SO"

echo "SELFTEST T2a PASS"
exit 0
