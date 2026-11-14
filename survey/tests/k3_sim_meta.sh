#!/bin/bash
# Read-only: what do the nr_ulsim / nr_dlsim numbers mean? (thread options, which timer the
# "Statistics" line belongs to, full timing block of one DL run)
exec </dev/null
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
O=/opt/oai/k3_results_20261114
S=/opt/oai/openairinterface5g
cd $B || exit 1
echo "### nr_ulsim -h: thread / numerology / antenna / iteration options"
timeout 20 ./nr_ulsim -h 2>&1 | grep -iE 'thread|pool|numerology|-u |iteration|antenna|-C |-I ' | cut -c1-170 | head -20
echo "### thread pool setup in ulsim.c / dlsim.c"
grep -nE 'initFloatingCoresTpool|initNamedTpool|threadCnt|case .C.:' $S/openair1/SIMULATION/NR_PHY/ulsim.c $S/openair1/SIMULATION/NR_PHY/dlsim.c | cut -c1-190 | head -20
echo "### dlsim 106 PRB: full timing block"
grep -nE ' us \(|Statistics|trials' $O/dlsim_106prb_simde.txt | cut -c1-150 | head -60
echo "### ulsim 51 PRB rvv: lines around Statistics"
grep -n -B3 'Statistics std' $O/ulsim_51prb_rvv.txt | cut -c1-150
echo SIM_META_DONE
