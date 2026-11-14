#!/bin/bash
# k3: verify that a100_exec.py really lands the child on A100 with VLEN=1024, despite the
# kernel message "hmp_set_ai_thread: ... vector has been enabled already!!!".
exec </dev/null
T=/opt/oai/k3_tests
O=/opt/oai/k3_results_20261114
{
echo "# machine=k3 $(uname -r) date=$(date '+%F %T %Z')"
gcc -O2 -march=rv64gcv -o $T/vl_check $T/vl_check.c || exit 1
echo "## X100, taskset -c 4-7"
taskset -c 4-7 $T/vl_check
echo "## a100_exec.py 8-11 (same launcher as the *_a100 runs)"
python3 $T/a100_exec.py 8-11 $T/vl_check; echo "exit=$?"
echo "## plain taskset -c 8-11 without registration (what happens if registration fails)"
timeout 20 taskset -c 8-11 $T/vl_check; echo "exit=$?"
echo "## dmesg tail"
dmesg | tail -4 | grep -iE 'hmp|vector|ai_thread'
} 2>&1 | tee $O/diag_vl_check.txt
