#!/bin/bash
# nr_ulsim on k3 gives BLER=1 (negative CRC) at 25 dB although channel BER is 0.
# Narrow it down: TB size / segment count, LDPC library variant, and the decoder-only test.
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
O=/opt/oai/k3_results_20261114
cd $B || exit 1
export SPACEMIT_NO_HMP=1
one() { # label, args...
  local label=$1; shift
  local out=$O/diag_$label.txt
  echo "# machine=k3 date=$(date '+%F %T') cmd: $*" > $out
  timeout 120 taskset -c 4-7 "$@" >> $out 2>&1
  echo "exit=$?" >> $out
  printf '%-22s ' "$label"
  grep -E 'n_errors' $out | tail -1 | sed -E 's/SNR [0-9.]+: //' | cut -c1-110
  grep -E 'TBS [0-9]+' $out | tail -1 | grep -oE 'TBS [0-9]+ bits/slot'
  grep -F 'ULSCH segments decoding time' $out | tail -1 | cut -c1-80
  grep -E 'Assertion|Segmentation|Illegal|undefined symbol|not found' $out | head -2 | cut -c1-160
}
echo "## A. TB size sweep, default libldpc (SIMDe)"
one m0_r5     ./nr_ulsim -n 20 -s 25 -S 25.2 -m 0  -R 106 -r 5   -P
one m9_r25    ./nr_ulsim -n 20 -s 25 -S 25.2 -m 9  -R 106 -r 25  -P
one m9_r50    ./nr_ulsim -n 20 -s 25 -S 25.2 -m 9  -R 106 -r 50  -P
one m16_r20   ./nr_ulsim -n 20 -s 25 -S 25.2 -m 16 -R 106 -r 20  -P
one m16_r51   ./nr_ulsim -n 20 -s 25 -S 25.2 -m 16 -R 106 -r 51  -P
echo "## B. library variants at a failing point (m16 r51)"
ls $B | grep -E '^libldpc.*\.so$' | tr '\n' ' '; echo
one m16_r51_orig     ./nr_ulsim -n 20 -s 25 -S 25.2 -m 16 -R 106 -r 51 -P --loader.ldpc.shlibversion _orig
one m16_r51_spacemit ./nr_ulsim -n 20 -s 25 -S 25.2 -m 16 -R 106 -r 51 -P --loader.ldpc.shlibversion _spacemit
echo "## C. decoder-only sanity with today's rebuilt libldpc.so (ldpctest, BG1 K'=8448 R1/3, 3.0-3.2 dB)"
timeout 120 taskset -c 4-7 ./ldpctest -n 20 -s 3.0 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5 > $O/diag_ldpctest_simde.txt 2>&1
grep -iE 'BLER|errors' $O/diag_ldpctest_simde.txt | head -4 | cut -c1-160
cat ldpctest_BG_0_Zc_0_rate_1-3_Kprime_8448_maxit_5.txt 2>/dev/null | head -4 | cut -c1-200
echo BLER_DIAG_DONE
