#!/bin/bash
# k3: apply the segment-encoder shift fix, rebuild what depends on it, re-check decoding.
exec </dev/null
T=/opt/oai/k3_tests
O=/opt/oai/k3_results_20261114
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
L=/opt/oai/build_segenc_20261114.log
rm -f $O/SEGENC_DONE
{
echo "# machine=k3 date=$(date '+%F %T')"
python3 $T/apply_segenc_riscv_shift.py || { echo PATCH_FAILED; exit 1; }
cd /opt/oai/openairinterface5g && git diff --stat -- openair1/PHY/CODING/nrLDPC_coding/nrLDPC_coding_segment/nrLDPC_coding_segment_encoder.c
cd $B || exit 1
nice ninja -j8 ldpc ldpc_orig ldpc_spacemit nr_ulsim nr_dlsim ldpctest 2>&1 | tail -15
echo "ninja_exit=${PIPESTATUS[0]}"
ls -l --time-style=+%H:%M:%S libldpc.so libldpc_orig.so libldpc_spacemit.so nr_ulsim nr_dlsim
export SPACEMIT_NO_HMP=1
for a in "-m 0 -R 106 -r 5" "-m 16 -R 106 -r 51" "-m 16 -R 106 -r 106"; do
  echo "## nr_ulsim -n 20 -s 25 -S 25.2 $a -P"
  timeout 120 taskset -c 4-7 ./nr_ulsim -n 20 -s 25 -S 25.2 $a -P 2>&1 | grep -E 'n_errors|Avg round' | sed -E 's/SNR [0-9.]+: //' | cut -c1-150
done
echo "## nr_dlsim -n 20 -s 25 -S 25.2 -e 16 -R 106 -b 106 -P"
timeout 120 taskset -c 4-7 ./nr_dlsim -n 20 -s 25 -S 25.2 -e 16 -R 106 -b 106 -P 2>&1 | grep -E 'n_errors|Avg round' | sed -E 's/SNR [0-9.]+: //' | cut -c1-150
} > $L 2>&1
cp $L $O/diag_segenc_fix.txt
touch $O/SEGENC_DONE
