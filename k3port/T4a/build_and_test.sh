#!/bin/bash
# T4a self-test launcher. Run on k3, not on the session machine.
# Written 2026-11-14 on HXTJThinkPad. Not executed there.
exec </dev/null
set -eu
cd "$(dirname "$0")"

host=$(hostname 2>/dev/null || echo unknown)
rel=$(uname -r 2>/dev/null || echo unknown)
now=$(date '+%Y-%m-%dT%H:%M:%S%z' 2>/dev/null || echo unknown)
echo "machine=$host kernel=$rel time=$now cmd=$0"

if ! gcc -O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc -Wall -Wextra -o test_crc test_crc.c >compile.out 2>&1; then
  cat compile.out
  echo "SELFTEST T4a FAIL: compile"
  exit 1
fi
if [ -s compile.out ]; then
  echo "---- compile warnings ----"
  cat compile.out
fi

set +e
T4A_CPU=X100 SPACEMIT_NO_HMP=1 taskset -c 4-7 ./test_crc >x100.out 2>&1
x=$?
T4A_CPU=A100 python3 /opt/oai/k3_tests/a100_exec.py 8-11 ./test_crc >a100.out 2>&1
a=$?
set -e

echo "---- X100 exit=$x ----"
cat x100.out
echo "---- A100 exit=$a ----"
cat a100.out

x_pass=0
a_pass=0
if grep -q '^SELFTEST T4a PASS$' x100.out; then
  x_pass=1
fi
if grep -q '^SELFTEST T4a PASS$' a100.out; then
  a_pass=1
fi
if [ "$x_pass" -eq 1 ] && [ "$a_pass" -eq 1 ]; then
  echo "SELFTEST T4a PASS"
  exit 0
fi
echo "SELFTEST T4a FAIL: x100_exit=$x x100_pass=$x_pass a100_exit=$a a100_pass=$a_pass"
exit 1
