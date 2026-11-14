#!/bin/bash
set -e
echo $$ > /proc/set_ai_thread
echo "allowed: $(grep Cpus_allowed_list /proc/self/status)"
taskset -c 8-15 /tmp/packed_hd_bench 8448 8000
echo "==== also single A100 core ===="
taskset -c 8 /tmp/packed_hd_bench 8448 8000
