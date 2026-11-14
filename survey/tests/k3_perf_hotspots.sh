#!/bin/bash
# k3: function-level hotspots of the whole chain on X100 (cpu4-7), 40 MHz, RVV LDPC.
# Sampling with the software clock (works without a PMU driver). The simulators also contain
# the UE side and the channel model, so the report mixes gNB, UE and channel functions.
exec </dev/null
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
O=/opt/oai/k3_results_20261114
cd $B || exit 1
rm -f $O/PERF_DONE
export SPACEMIT_NO_HMP=1
prof() { # name, cmd...
  local n=$1; shift
  perf record -e cpu-clock -F 1999 -o $O/perf_$n.data -- taskset -c 4-7 "$@" > $O/perf_$n.run.txt 2>&1
  { echo "# machine=k3 $(uname -r) date=$(date '+%F %T %Z') cores=4-7 perf cpu-clock 1999 Hz cmd: $*"
    perf report -i $O/perf_$n.data --stdio --sort dso,symbol --percent-limit 0.7 2>/dev/null | grep -vE '^$|^#' | cut -c1-150
    echo "## by dso"
    perf report -i $O/perf_$n.data --stdio --sort dso --percent-limit 0.5 2>/dev/null | grep -vE '^$|^#' | cut -c1-120
  } > $O/perf_$n.txt
}
prof ul106_rvv ./nr_ulsim -n 300 -s 25 -S 25.2 -m 16 -R 106 -r 106 -W 1 -y 1 -z 1 -P --loader.ldpc.shlibversion _spacemit
prof dl106     ./nr_dlsim -n 300 -s 25 -S 25.2 -e 16 -R 106 -b 106 -x 1 -y 1 -z 1 -P
sync
touch $O/PERF_DONE
