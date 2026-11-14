#!/bin/bash
# Quick capability probes on the SpacemiT K3 board (machine: k3). ~3 minutes.
# Outputs: /tmp/k3_quick_20261114/*.txt   (copied back to the sync tree by the caller)
# Stages: crypto | fft | jitter | tcm   (run all if no argument)
T=/tmp/k3_tests
O=/tmp/k3_quick_20261114
mkdir -p $O
cd $T || exit 1
X=4          # X100 test core
A=12         # A100 test core
stage=${1:-all}
hdr() { echo "# machine=k3 $(uname -r) date=$(date '+%F %T %Z') stage=$1"; }

if [ "$stage" = all ] || [ "$stage" = crypto ]; then
  f=$O/crypto.txt; hdr crypto > $f
  openssl version >> $f
  for alg in aes-128-ctr aes-128-gcm sm4-ctr chacha20-poly1305 sha256 sm3; do
    for bytes in 1024 16384; do
      for cfg in X100 X100_novec A100; do
        case $cfg in
          X100)       out=$(taskset -c $X openssl speed -elapsed -seconds 1 -bytes $bytes -evp $alg 2>/dev/null | tail -1) ;;
          X100_novec) out=$(OPENSSL_riscvcap=rv64gc taskset -c $X openssl speed -elapsed -seconds 1 -bytes $bytes -evp $alg 2>/dev/null | tail -1) ;;
          A100)       out=$(python3 $T/a100_exec.py $A openssl speed -elapsed -seconds 1 -bytes $bytes -evp $alg 2>/dev/null | tail -1) ;;
        esac
        echo "$cfg bytes=$bytes :: $out" >> $f
      done
    done
  done
  sync
fi

if [ "$stage" = all ] || [ "$stage" = fft ]; then
  f=$O/fft.txt; hdr fft > $f
  gcc -O2 fftbench.c -o fftbench -lfftw3f -lm 2>> $f
  echo "## X100 cpu$X" >> $f; taskset -c $X ./fftbench >> $f 2>&1
  echo "## A100 cpu$A" >> $f; python3 $T/a100_exec.py $A ./fftbench >> $f 2>&1
  sync
fi

if [ "$stage" = all ] || [ "$stage" = jitter ]; then
  f=$O/jitter.txt; hdr jitter > $f
  echo "# kernel preempt model: $(cat /sys/kernel/debug/sched/preempt 2>/dev/null)  realtime=$(cat /sys/kernel/realtime 2>/dev/null || echo n/a)  isolated='$(cat /sys/devices/system/cpu/isolated)'" >> $f
  gcc -O2 jitter.c -o jitter 2>> $f
  echo "## idle, X100 cpu5, 500us period, 12s" >> $f; taskset -c 5 ./jitter 500 12 >> $f 2>&1
  echo "## idle, A100 cpu13, 500us period, 12s" >> $f; python3 $T/a100_exec.py 13 ./jitter 500 12 >> $f 2>&1
  # background load: 4 busy X100 cores + file I/O (on rootfs, removed afterwards)
  taskset -c 0-3 openssl speed -multi 4 -seconds 30 sha256 > /dev/null 2>&1 &
  LP=$!
  ( dd if=/dev/zero of=/opt/oai/.jit_io bs=1M count=1500 conv=fdatasync > /dev/null 2>&1; rm -f /opt/oai/.jit_io ) &
  IP=$!
  sleep 1
  echo "## loaded (4 busy X100 cores + 1.5 GB file write), X100 cpu5, 500us, 12s" >> $f; taskset -c 5 ./jitter 500 12 >> $f 2>&1
  echo "## loaded, A100 cpu13, 500us, 12s" >> $f; python3 $T/a100_exec.py 13 ./jitter 500 12 >> $f 2>&1
  kill $LP 2>/dev/null; pkill -f 'openssl speed -multi' 2>/dev/null; wait $IP 2>/dev/null; rm -f /opt/oai/.jit_io
  sync
fi

if [ "$stage" = all ] || [ "$stage" = tcm ]; then
  f=$O/tcm.txt; hdr tcm > $f
  gcc -O3 -march=rv64gcv_zvl256b tcm_bench.c -o tcm_bench 2>> $f
  sync
  echo "## A100 cpu8" >> $f;  python3 $T/a100_exec.py 8 ./tcm_bench >> $f 2>&1; sync
  echo "## A100 cpu12" >> $f; python3 $T/a100_exec.py 12 ./tcm_bench >> $f 2>&1; sync
  # X100 run only measures heap now: tcm_bench refuses to touch /dev/tcm on a non-A100 core.
  echo "## X100 cpu4" >> $f;  taskset -c 4 ./tcm_bench >> $f 2>&1; sync
fi
echo QUICK_DONE stage=$stage
