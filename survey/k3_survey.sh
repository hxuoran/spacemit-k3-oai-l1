#!/bin/bash
# Read-only survey of the SpacemiT K3 board (k3). No writes outside /tmp.
sec() { echo; echo "######## $1 ########"; }

sec "identity"
hostname; date; uptime
cat /etc/os-release 2>/dev/null | head -6
uname -a
cat /proc/cmdline

sec "firmware / boot chain"
cat /proc/device-tree/model 2>/dev/null; echo
cat /proc/device-tree/compatible 2>/dev/null | tr '\0' ' '; echo
ls /sys/firmware/ 2>/dev/null
dmesg 2>/dev/null | grep -iE 'opensbi|sbi spec|sbi impl|u-boot|efi|machine model|Linux version' | head -20
dpkg -l 2>/dev/null | grep -iE 'opensbi|u-boot|bianbu-esos|spacemit|k3x|linux-image|firmware' | awk '{print $2, $3}' | head -60

sec "cpu topology / isa"
lscpu | head -30
for c in 0 8; do echo "cpu$c isa:"; grep -A6 "^processor.*: $c$" /proc/cpuinfo | grep -E 'model name|isa|mvendorid|marchid' ; done
for c in 0 4 8 12; do
  echo "cpu$c: cur=$(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_cur_freq 2>/dev/null) gov=$(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_governor 2>/dev/null) avail=$(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_available_governors 2>/dev/null)"
done
cat /sys/devices/system/cpu/isolated 2>/dev/null; echo "(isolated above)"
cat /sys/devices/system/cpu/online 2>/dev/null
ls /proc/set_ai_thread 2>/dev/null

sec "caches"
for c in 0 8; do
  for i in /sys/devices/system/cpu/cpu$c/cache/index*; do
    [ -d "$i" ] && echo "cpu$c $(cat $i/level) $(cat $i/type) $(cat $i/size) shared=$(cat $i/shared_cpu_list)"
  done
done

sec "kernel realtime config"
KCFG=/boot/config-$(uname -r)
[ -f "$KCFG" ] || KCFG=/proc/config.gz
echo "config source: $KCFG"
if [ "$KCFG" = /proc/config.gz ]; then ZC="zcat $KCFG"; else ZC="cat $KCFG"; fi
$ZC 2>/dev/null | grep -E '^CONFIG_(PREEMPT|PREEMPT_RT|PREEMPT_DYNAMIC|HZ|NO_HZ_FULL|RCU_NOCB_CPU|CPU_ISOLATION|HUGETLBFS|TRANSPARENT_HUGEPAGE|VFIO|VFIO_PCI|UIO|IOMMU_SUPPORT|RISCV_IOMMU|XDP_SOCKETS|PTP_1588_CLOCK|NETWORK_PHY_TIMESTAMPING|SCHED_DEADLINE|RISCV_ISA_V|RISCV_ISA_V_DEFAULT_ENABLE|KVM|USB_GADGET|USB_XHCI_HCD|DRM_ACCEL|ARCH_SPACEMIT)[=_A-Z0-9]*' | sort | head -80
cat /sys/kernel/realtime 2>/dev/null && echo "(sys/kernel/realtime above)"
grep -E 'Huge|MemTotal|MemFree|MemAvailable' /proc/meminfo
cat /sys/kernel/mm/transparent_hugepage/enabled 2>/dev/null

sec "memory / numa"
free -g | head -3
ls /sys/devices/system/node/ 2>/dev/null | head

sec "pci"
lspci -nn 2>/dev/null | head -40 || echo "no lspci"
ls /sys/bus/pci/devices/ 2>/dev/null | head -20
ls /sys/bus/pci/slots/ 2>/dev/null

sec "usb"
lsusb 2>/dev/null | head -30
lsusb -t 2>/dev/null | head -40

sec "network"
ip -br link
ip -br addr
for n in $(ls /sys/class/net | grep -vE '^lo$'); do
  echo "--- $n"; ethtool -i $n 2>/dev/null | head -5; ethtool $n 2>/dev/null | grep -E 'Speed|Link detected|Supported link modes' | head -4
  ethtool -T $n 2>/dev/null | grep -E 'PTP Hardware Clock|hardware-(transmit|receive|raw-clock)' | head -5
done
ls /dev/ptp* 2>/dev/null

sec "accelerators / AI"
ls /dev | grep -iE 'npu|dri|accel|video|media|vpu|tcm|ime|rpmsg|esos|mem' | head -40
ls /sys/class/ | tr '\n' ' '; echo
ls /sys/class/accel /sys/class/drm /sys/class/remoteproc /sys/class/rpmsg 2>/dev/null
for r in /sys/class/remoteproc/*; do [ -d "$r" ] && echo "$r name=$(cat $r/name 2>/dev/null) state=$(cat $r/state 2>/dev/null) fw=$(cat $r/firmware 2>/dev/null)"; done
lsmod | awk '{print $1}' | tr '\n' ' '; echo
dmesg 2>/dev/null | grep -iE 'npu|ime|a100|x100|tcm|remoteproc|rcpu|esos|vector|riscv_v|hwprobe|ai thread|hmp' | head -40
dpkg -l 2>/dev/null | grep -iE 'onnx|spacengine|spacemit-ort|tflite|llama|ollama|openvino|tvm|iree|ncnn|blas|blis|fftw|dpdk|uhd|srsran|liquid|volk|gnuradio|limesuite|soapy|bladerf|hackrf' | awk '{print $2, $3}' | head -60

sec "toolchain"
gcc --version | head -1
gcc -march=help 2>&1 | head -0
gcc -Q --help=target -march=rv64gcv 2>/dev/null | grep -E 'mtune|mcpu|march' | head -5
gcc --target-help 2>/dev/null | grep -iE 'spacemit|x100|a100|x60' | head -10
clang --version 2>/dev/null | head -1
python3 --version; cmake --version | head -1; ninja --version

sec "storage"
df -h / /opt 2>/dev/null
lsblk -o NAME,SIZE,TYPE,MOUNTPOINT,MODEL 2>/dev/null | head -20

sec "thermal / power"
for z in /sys/class/thermal/thermal_zone*; do [ -d "$z" ] && echo "$(cat $z/type) $(cat $z/temp)"; done 2>/dev/null | head -20

sec "/opt/oai tree (recent)"
ls -la /opt/oai/ 2>/dev/null
find /opt/oai -maxdepth 2 -newermt '2026-11-12 11:00' -not -path '*/build/*' 2>/dev/null | head -60

sec "oai git state"
cd /opt/oai/openairinterface5g 2>/dev/null && {
  git log --oneline -5 2>/dev/null
  git status --short 2>/dev/null | head -60
  git stash list 2>/dev/null | head
  git branch -a 2>/dev/null | head
  git remote -v 2>/dev/null
}

sec "recent files anywhere relevant (since 11-12 11:00)"
find /root /opt /home /tmp -xdev -type f -newermt '2026-11-12 11:00' \
  -not -path '*/build/*' -not -path '*/.cache/*' -not -path '*/proc/*' \
  -not -name '*.o' -not -name '*.d' 2>/dev/null | head -150

sec "build dir recent binaries"
ls -lat /opt/oai/openairinterface5g/cmake_targets/ran_build/build/ 2>/dev/null | grep -vE '^d' | head -40

sec "shell history (work-related lines only, credential-looking lines dropped)"
grep -E 'ldpctest|softmodem|ulsim|dlsim|polartest|smallblocktest|cmake|ninja|git |dpdk|uhd|perf |taskset|set_ai_thread|cyclictest|stress|iperf|apt|pip|llama|onnx|ollama' /root/.bash_history 2>/dev/null \
  | grep -viE 'token|passw|secret|key=|vfio' | tail -120

sec "running procs"
ps -eo pid,etime,pcpu,pmem,comm --sort=-pcpu | head -15
echo SURVEY_DONE
