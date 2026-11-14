#!/bin/bash
# Build and run mmx_shift_test.c on k3 with plain -O2 and with the vector flags, on one X100 core.
exec </dev/null
T=/opt/oai/k3_tests
O=/opt/oai/k3_results_20261114
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
{
echo "# machine=k3 $(uname -r) date=$(date '+%F %T') gcc=$(gcc -dumpfullversion)"
echo "# simde header: $(ls /usr/include/simde/x86/mmx.h 2>/dev/null || echo 'not in /usr/include')"
echo "# -march flags OAI uses for the segment encoder:"
grep -A6 'nrLDPC_coding_segment_encoder.c.o:' $B/build.ninja | grep -oE '\-march=[^ ]+|\-O[0-3s]' | sort -u | tr '\n' ' '; echo
for fl in "-O2" "-O2 -march=rv64gcv" "-O3 -march=rv64gcv_zvl256b"; do
  echo "## gcc $fl"
  gcc $fl -o $T/mmx_shift_test $T/mmx_shift_test.c 2>&1 | head -5
  taskset -c 4 $T/mmx_shift_test; echo "exit=$?"
done
} 2>&1 | tee $O/diag_mmx_shift.txt
