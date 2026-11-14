#!/bin/bash
# 等到 nr_ulsim / nr_dlsim 都不在跑。超时约 20 分钟。
exec </dev/null
i=0
while true; do
  u=$(pgrep -x nr_ulsim || true)
  d=$(pgrep -x nr_dlsim || true)
  if [ -z "$u" ] && [ -z "$d" ]; then
    echo SIMS_IDLE
    exit 0
  fi
  i=$((i + 1))
  if [ "$i" -gt 600 ]; then
    echo SIMS_BUSY
    exit 1
  fi
  sleep 2
done
