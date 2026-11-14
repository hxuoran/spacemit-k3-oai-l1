#!/bin/bash
# Read-only: parts of the UL/DL-SCH chain that ldpctest does not exercise (segment encoder,
# rate matching, interleaving) -- local diffs and arch-specific branches. Explicit files only.
exec </dev/null
S=/opt/oai/openairinterface5g
cd $S || exit 1
C=openair1/PHY/CODING
echo "### git diff: segment encoder"
git diff -- $C/nrLDPC_coding/nrLDPC_coding_segment/nrLDPC_coding_segment_encoder.c | cut -c1-190
echo "### git diff: sse_intrin.h"
git diff -- openair1/PHY/sse_intrin.h | cut -c1-190
echo "### git diff: CODING/CMakeLists.txt"
git diff -- $C/CMakeLists.txt | cut -c1-190
echo "### arch branches in rate matching / interleaving"
grep -nE '^#\s*(if|ifdef|ifndef|elif|else|endif)|__AVX|__aarch64__|simde_|_mm[0-9]*_' $C/nr_rate_matching.c | cut -c1-170 | head -80
echo "### arch branches in segment encoder"
grep -nE '^#\s*(if|ifdef|ifndef|elif|else|endif)|__AVX|__aarch64__|__riscv' $C/nrLDPC_coding/nrLDPC_coding_segment/nrLDPC_coding_segment_encoder.c | cut -c1-170 | head -60
echo CHAIN_PROBE_DONE
