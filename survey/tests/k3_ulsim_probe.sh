#!/bin/bash
# First look at full PUSCH/PDSCH chain timing on k3 (X100 cores 4-7 only).
# PHY outside LDPC is still x86-SIMD-through-SIMDe. LDPC: default libldpc (SIMDe) vs libldpc_spacemit (RVV).
# Output: /opt/oai/k3_results_20261114/ulsim_*.txt, dlsim_*.txt  (persistent: /tmp is wiped on reboot and the
# USB link drops now and then, so run this detached: setsid nohup bash k3_ulsim_probe.sh &)
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
O=/opt/oai/k3_results_20261114
mkdir -p $O
rm -f $O/DONE
cd $B || exit 1
export SPACEMIT_NO_HMP=1
hdr() { echo "# machine=k3 $(uname -r) date=$(date '+%F %T %Z') cores=4-7 cmd: $*"; }

run() { # name, binary, args...
  local name=$1; shift
  hdr "$*" > $O/$name.txt
  timeout 300 taskset -c 4-7 "$@" >> $O/$name.txt 2>&1
  echo "exit=$?" >> $O/$name.txt
}

RVV="--loader.ldpc.shlibversion _spacemit"
for prb in 51 106 273; do
  run ulsim_${prb}prb_simde ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R $prb -r $prb -W 1 -y 1 -z 1 -P
  run ulsim_${prb}prb_rvv   ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R $prb -r $prb -W 1 -y 1 -z 1 -P $RVV
done
run dlsim_106prb_simde ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R 106 -b 106 -x 1 -y 1 -z 1 -P
run dlsim_273prb_simde ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R 273 -b 273 -x 1 -y 1 -z 1 -P
sync
echo ULSIM_PROBE_DONE > $O/DONE
echo ULSIM_PROBE_DONE
