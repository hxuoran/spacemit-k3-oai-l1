#!/bin/bash
# Read-only check on k3 after the 2026-11-14 04:21 USB drop + reboot.
# Looks at the previous boot's kernel log (the boot in which the TCM test ran) and verifies OAI build artifacts.
sec() { echo; echo "######## $1 ########"; }

sec "now"
date; uptime
journalctl --list-boots 2>/dev/null | tail -5

sec "previous boot: last 40 kernel lines"
journalctl -k -b -1 --no-pager -o short-precise 2>/dev/null | tail -40 | cut -c1-230

sec "previous boot: kernel lines matching usb gadget / errors (04:05 onward)"
journalctl -k -b -1 --no-pager -o short-precise --since "2026-11-14 04:05" 2>/dev/null \
  | grep -iE 'dwc3|gadget|g_ether|usb0|udc|ncm|typec|fusb|oops|panic|BUG|unable to handle|segfault|rcu.*stall|hung|watchdog|thermal|tcm|hmp_|error|fail' \
  | grep -v 'vector has been enabled already' | tail -60 | cut -c1-230

sec "previous boot: count of hmp warnings, first/last timestamps of kernel log"
journalctl -k -b -1 --no-pager 2>/dev/null | grep -c 'vector has been enabled already'
journalctl -k -b -1 --no-pager -o short-precise 2>/dev/null | head -1 | cut -c1-60
journalctl -k -b -1 --no-pager -o short-precise 2>/dev/null | tail -1 | cut -c1-60

sec "previous boot: how it ended (systemd shutdown markers)"
journalctl -b -1 --no-pager -o short-precise 2>/dev/null | grep -iE 'Reached target.*(Shutdown|Reboot|Power-Off)|systemd-shutdown|Stopping|reboot: |Power key|power button|Shutting down' | tail -8 | cut -c1-200

sec "current boot: usb gadget lines"
dmesg | grep -iE 'dwc3|gadget|g_ether|usb0|udc|typec|fusb' | tail -15 | cut -c1-200

sec "filesystem / artifacts"
dmesg | grep -iE 'EXT4-fs|recovery|orphan|journal' | head -8 | cut -c1-200
B=/opt/oai/openairinterface5g/cmake_targets/ran_build/build
ls -la $B/nr_ulsim $B/nr_dlsim $B/ldpctest $B/libldpc.so $B/libldpc_spacemit.so 2>&1 | cut -c1-140
tail -c 200 /opt/oai/build_ulsim_20261114.log | tr '\r' '\n' | tail -2 | cut -c1-160
ls -la /dev/tcm /proc/set_ai_thread
for z in /sys/class/thermal/thermal_zone*; do echo -n "$(cat $z/type)=$(cat $z/temp) "; done; echo
echo POSTCHECK_DONE
