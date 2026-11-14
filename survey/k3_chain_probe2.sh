#!/bin/bash
# Read-only: the generic (#else) branch of the segment encoder that riscv64 takes, and
# where rate matching / interleaving / de-rate-matching live in this OAI version.
exec </dev/null
S=/opt/oai/openairinterface5g
cd $S || exit 1
E=openair1/PHY/CODING/nrLDPC_coding/nrLDPC_coding_segment/nrLDPC_coding_segment_encoder.c
echo "### segment encoder lines 30-50 and 130-180"
sed -n '30,50p;130,180p' $E | cut -c1-180
echo "### definitions of rate matching / interleaving"
grep -rnE '^(void|int|uint32_t|static.*) +nr_(de)?interleaving_ldpc|^(void|int|uint32_t|static.*) +nr_rate_matching_ldpc(_rx)?' openair1/PHY --include=*.c | cut -c1-200
echo "### git log head"
git log --oneline -1 | cut -c1-120
echo CHAIN_PROBE2_DONE
