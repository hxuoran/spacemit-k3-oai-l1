#!/bin/bash
# Read-only probe #2 on k3: TCM / AI-DMA interfaces, tool availability, RT kernel availability.
sec() { echo; echo "######## $1 ########"; }

sec "tcm / aidma"
ls -la /dev/tcm 2>/dev/null
ls /sys/class/ai_dma /sys/class/aidma_list /sys/class/udma 2>/dev/null
ls /sys/devices/platform 2>/dev/null | grep -iE 'tcm|dma|ai|ime|rcpu' | head -20
ls /sys/bus/platform/drivers 2>/dev/null | grep -iE 'tcm|aidma|ai_dma|udma|rcpu|hmp|ethercat|ethqos' | head -20
dmesg 2>/dev/null | grep -iE 'tcm|aidma|ai_dma|ai-dma|udma' | head -20
find /usr/include /usr/local/include -iname '*tcm*' -o -iname '*aidma*' -o -iname '*spacemit*' -o -iname '*spine*' 2>/dev/null | head -20
find /usr/lib /usr/local/lib /opt -maxdepth 4 \( -iname '*tcm*' -o -iname '*aidma*' -o -iname '*spine*' -o -iname '*ime*.so*' \) 2>/dev/null | grep -v python | head -20
dpkg -l 2>/dev/null | grep -iE 'tcm|spine|aidma|spacemit|bianbu-' | awk '{print $2, $3}' | head -40
grep -rIl 'tcm' /usr/share/doc/*spacemit* /usr/share/doc/*bianbu* 2>/dev/null | head

sec "tools"
for t in openssl perf cyclictest stress-ng numactl hwloc-ls lstopo dpdk-testpmd uhd_find_devices ptp4l phc2sys ethtool tc turbostat llama-cli ollama python3 pip3 git make gcc clang; do
  p=$(command -v $t 2>/dev/null); echo "$t: ${p:-MISSING}"
done
openssl version -a 2>/dev/null | head -8
python3 -c "import numpy; print('numpy', numpy.__version__)" 2>&1 | tail -1
python3 -c "import onnxruntime as o; print('ort', o.__version__, o.get_available_providers())" 2>&1 | tail -1

sec "apt cache: rt kernel / dpdk / uhd / rt-tests / linuxptp (from cached lists, no network)"
for p in linux-image-6.18.3-rt rt-tests dpdk libuhd-dev uhd-host linuxptp stress-ng spacemit-ort llama.cpp spine-runtime; do
  echo "--- $p"; apt-cache policy $p 2>/dev/null | head -3
done
apt-cache search --names-only 'linux-image.*rt' 2>/dev/null | head
apt-cache search spacemit 2>/dev/null | head -40

sec "boot env"
cat /boot/env_k3.txt 2>/dev/null
ls /boot | head -30

sec "hmp proc iface"
ls -la /proc/set_ai_thread
grep -iE 'hmp|ai' /proc/self/status | head
ls /proc/sys/kernel | grep -iE 'hmp|ai_|sched_' | head -20
ls /sys/kernel/debug/sched 2>/dev/null | head

sec "irq distribution (top lines)"
head -3 /proc/interrupts | cut -c1-200
grep -iE 'r8127|enP2|eth|gmac|usb|xhci' /proc/interrupts | cut -c1-220 | head -12

sec "oai build targets state"
cd /opt/oai/openairinterface5g/cmake_targets/ran_build/build && {
  for t in nr_ulsim nr_dlsim nr_pbchsim nr_prachsim nr-softmodem nr-uesoftmodem polartest smallblocktest dftest; do
    n=$(ninja -n $t 2>/dev/null | grep -cE '^\[')
    echo "$t: remaining_steps=$n exists=$( [ -x ./$t ] && echo yes || echo no )"
  done
}
echo PROBE2_DONE
