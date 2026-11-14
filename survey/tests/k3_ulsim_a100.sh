#!/bin/bash
# k3: the same single-thread whole-chain points as k3_ulsim_probe.sh, but on the A100 cluster
# (VLEN=1024, cpus 8-11) so they can be put next to the X100 (VLEN=256) numbers.
# a100_exec.py registers the process in /proc/set_ai_thread before any vector code runs and
# then execs taskset; SPACEMIT_NO_HMP=1 stops libldpc_spacemit from trying to re-bind.
# Never touches /dev/tcm.
exec </dev/null
T=/opt/oai/k3_tests
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
O=/opt/oai/k3_results_20261114
cd $B || exit 1
rm -f $O/A100_DONE
export SPACEMIT_NO_HMP=1
RVV="--loader.ldpc.shlibversion _spacemit"
run() { # name, args...
  local f=$O/$1.txt; shift
  echo "# machine=k3 $(uname -r) date=$(date '+%F %T %Z') cores=8-11 (A100, via a100_exec.py) cmd: $*" > $f
  timeout 600 python3 $T/a100_exec.py 8-11 "$@" >> $f 2>&1
  echo "exit=$?" >> $f
}
dmesg | tail -3 > $O/a100_dmesg_before.txt
for prb in 51 106 273; do
  run ulsim_${prb}prb_simde_a100 ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R $prb -r $prb -W 1 -y 1 -z 1 -P
  run ulsim_${prb}prb_rvv_a100   ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R $prb -r $prb -W 1 -y 1 -z 1 -P $RVV
done
run dlsim_106prb_simde_a100 ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R 106 -b 106 -x 1 -y 1 -z 1 -P
run dlsim_273prb_simde_a100 ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R 273 -b 273 -x 1 -y 1 -z 1 -P
dmesg | tail -12 | grep -iE 'hmp|vector|ai_thread|oops|segfault|illegal' > $O/a100_dmesg_after.txt
sync
touch $O/A100_DONE
