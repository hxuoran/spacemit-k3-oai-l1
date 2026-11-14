#!/bin/bash
# 把最新一份 T6 结果拷到固定文件名，方便取回。不改结果目录里的原件。
exec </dev/null
newest=$(ls -1t /opt/oai/k3_port/results/T6_selftest_*.txt | head -n 1)
cp "$newest" /opt/oai/k3_port/T6/last_selftest.txt
printf '%s\n' "$newest" > /opt/oai/k3_port/T6/last_selftest_path.txt
echo SAVED
