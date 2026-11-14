#!/bin/bash
# k3: same UL points as k3_ulsim_probe.sh but with a 4-thread pool (-C 4) on X100 cores 4-7,
# RVV LDPC library. Shows how much of the single-thread decode time the pool removes.
exec </dev/null
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
O=/opt/oai/k3_results_20261114
cd $B || exit 1
rm -f $O/MT_DONE
export SPACEMIT_NO_HMP=1
for prb in 51 106 273; do
  f=$O/ulsim_${prb}prb_rvv_C4.txt
  cmd="./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R $prb -r $prb -W 1 -y 1 -z 1 -C 4 -P --loader.ldpc.shlibversion _spacemit"
  echo "# machine=k3 $(uname -r) date=$(date '+%F %T %Z') cores=4-7 cmd: $cmd" > $f
  timeout 300 taskset -c 4-7 $cmd >> $f 2>&1
  echo "exit=$?" >> $f
done
sync
touch $O/MT_DONE
