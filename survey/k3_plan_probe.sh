#!/bin/bash
# Read-only facts needed for the porting plan (k3). No installs, no /dev/tcm.
exec </dev/null
S=/opt/oai/openairinterface5g
B=$S/cmake_targets/ran_build/build
echo "### profilers"
for t in perf gprof valgrind bpftrace; do printf '%s: ' $t; command -v $t || echo none; done
ls /usr/bin/perf* /usr/lib/linux-tools*/perf 2>/dev/null | head
apt-cache policy linux-perf linux-tools-common linux-tools-generic 2>/dev/null | grep -E '^[a-z]|Installed|Candidate' | head -9
cat /proc/sys/kernel/perf_event_paranoid
echo "### OAI tree git state"
cd $S && git branch --show-current && git status --short | wc -l && git stash list | wc -l
echo "### compile flags of one PHY object"
grep -m1 -A8 'nr_ulsch_demodulation.c.o:' $B/build.ninja | grep -E 'FLAGS|DEFINES' | cut -c1-600
grep -E 'CMAKE_BUILD_TYPE|CMAKE_C_FLAGS:|CMAKE_C_COMPILER:' $B/CMakeCache.txt | cut -c1-300
echo "### DFT interface and loader"
grep -nE 'dft_implementation|idft_implementation|typedef.*dft|load_dftslib|shlibversion' $S/openair1/PHY/TOOLS/tools_defs.h $S/openair1/PHY/TOOLS/dfts_load.c 2>/dev/null | cut -c1-200 | head -24
echo "### fftw dev"
ls /usr/include/fftw3.h /usr/lib/riscv64-linux-gnu/libfftw3f.so* 2>/dev/null
echo "### size of the arch-specific surface: files using x86 intrinsics under openair1/PHY (count per dir)"
grep -rlE '_mm(256|512)?_[a-z0-9_]+\(|simde_mm' $S/openair1/PHY --include=*.c --include=*.h 2>/dev/null | sed -E "s#$S/openair1/PHY/##; s#/[^/]+\$##" | sort | uniq -c | sort -rn | head -25
echo PLAN_PROBE_DONE
