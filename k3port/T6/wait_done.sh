#!/bin/bash
# 等到 T6 的 SELFTEST_DONE 出现。超时 180 秒。
exec </dev/null
i=0
while [ ! -f /opt/oai/k3_port/T6/SELFTEST_DONE ]; do
  i=$((i + 1))
  if [ "$i" -gt 180 ]; then
    echo TIMEOUT
    exit 1
  fi
  sleep 1
done
echo DONE
