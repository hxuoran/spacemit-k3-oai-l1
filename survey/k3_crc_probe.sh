#!/bin/bash
# Read-only: how are CRC24A/B/16 and check_crc built on riscv64 in the OAI tree on k3?
# Every grep gets an explicit file and </dev/null so an empty match can never wait on stdin.
S=/opt/oai/openairinterface5g
C=$S/openair1/PHY/CODING
exec </dev/null
echo "### crc_byte.c lines 1-30 (USE_INTEL_CRC condition)"
sed -n '1,30p' $C/crc_byte.c | cut -c1-170
echo "### crc_byte.c lines 120-190 (crc24a / crc24b bodies)"
sed -n '120,190p' $C/crc_byte.c | cut -c1-170
echo "### where check_crc is defined"
grep -rnE '^(int|bool|uint32_t) +check_crc' $S/openair1/PHY --include=*.c | cut -c1-200 | head -5
f=$(grep -rlE '^(int|bool|uint32_t) +check_crc' $S/openair1/PHY --include=*.c | head -1)
if [ -n "$f" ]; then
  n=$(grep -nE '^(int|bool|uint32_t) +check_crc' "$f" | head -1 | cut -d: -f1)
  sed -n "${n},$((n+45))p" "$f" | cut -c1-170
else
  echo "check_crc definition not found in *.c under openair1/PHY"
fi
echo "### crc.h lines 300-345 (which clmul call is compiled)"
sed -n '300,345p' $C/crc.h | cut -c1-170
echo "### local modifications in these files vs git"
cd $S && git status --short openair1/PHY/CODING openair1/PHY/TOOLS openair1/PHY/sse_intrin.h 2>&1 | head -30
echo CRC_PROBE_DONE
