#!/bin/bash
set -e
nproc
ls -d /sys/devices/system/cpu/cpu[0-9]* | head -20
echo "==== run_a100_once ===="
cat /tmp/run_a100_once.py
echo "==== topology ===="
if [ -f /sys/devices/system/cpu/cpu0/topology/cluster_id ]; then
  for d in /sys/devices/system/cpu/cpu[0-9]*; do
    echo "$(basename "$d") cluster=$(cat "$d/topology/cluster_id" 2>/dev/null) package=$(cat "$d/topology/physical_package_id" 2>/dev/null)"
  done
fi
lscpu | head -40
echo "==== X100 ===="
taskset -c 0 /tmp/packed_hd_bench 8448 8000
echo "==== try A100 affinities ===="
for aff in 8 9 10 11 12 13 14 15 8-15 4 5 6 7; do
  if taskset -c "$aff" /tmp/packed_hd_bench 8448 2000 2>/tmp/pb_err; then
    echo "OK aff=$aff"
    taskset -c "$aff" /tmp/packed_hd_bench 8448 8000
    break
  else
    echo "fail aff=$aff: $(cat /tmp/pb_err)"
  fi
done
