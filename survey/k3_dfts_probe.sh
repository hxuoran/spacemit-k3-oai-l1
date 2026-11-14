#!/bin/bash
# Why does nr_ulsim fail with "Error loading dftsc decoder" on k3? Read-only.
S=/opt/oai/openairinterface5g
B=$S/cmake_targets/ran_build/build
echo "### loader lines from the failed run"
grep -iE 'dfts|LOADER|shlib' /opt/oai/k3_results_20261114/ulsim_51prb_simde.txt | cut -c1-240 | head -12
echo "### libdfts*.so in build dir"
ls -la $B/libdfts*.so 2>&1
echo "### dynamic symbols of libdfts.so"
nm -D --defined-only $B/libdfts.so 2>&1 | head -20
echo "### dfts_load.c (symbols it wants)"
sed -n '1,80p' $S/openair1/PHY/TOOLS/dfts_load.c | cut -c1-200
echo "### cmake: how dfts is built"
grep -rnE 'dfts|oai_dfts' $S/CMakeLists.txt $S/openair1/PHY/TOOLS/CMakeLists.txt $S/openair1/PHY/CMakeLists.txt 2>/dev/null | cut -c1-220 | head -30
echo "### dft sources present"
ls -la $S/openair1/PHY/TOOLS/ | grep -iE 'dft|fft' | cut -c1-140
echo "### arch guards in oai_dfts.c"
grep -nE '^#\s*(if|ifdef|ifndef|elif|else|endif|error|include)' $S/openair1/PHY/TOOLS/oai_dfts.c 2>/dev/null | cut -c1-160 | head -60
wc -l $S/openair1/PHY/TOOLS/oai_dfts*.c 2>/dev/null
echo DFTS_PROBE_DONE
