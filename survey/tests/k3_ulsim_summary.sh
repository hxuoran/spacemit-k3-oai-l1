#!/bin/bash
# Summarise nr_ulsim / nr_dlsim probe outputs on k3 (last statistics block of each file).
O=${1:-/opt/oai/k3_results_20261114}
cd $O || exit 1
for f in ulsim_*.txt dlsim_*.txt; do
  echo "=== $f"
  head -1 $f | cut -c1-200
  grep -E 'n_errors|Channel BLER' $f | tail -2 | cut -c1-230
  # last occurrence of each timing line
  for k in 'Total PHY proc rx' 'RX PUSCH time' 'ULSCH channel estimation time' 'RX PUSCH Symbol Processing time' \
           'ULSCH total decoding time' 'ULSCH segments decoding time' 'PHY_PROC_TX' 'OFDM_MOD_STATS' 'ULSCH_LDPC_ENCODING_STATS' \
           'Total PHY proc tx' 'DLSCH encoding time' 'DLSCH LDPC Encoding time' 'DLSCH modulation time' 'OFDM modulation' \
           'DLSCH total decoding time' 'DLSCH unscrambling' 'DLSCH Decoding time' 'RX PDSCH time' 'Channel estimation time' \
           'PDSCH rx demodulation' 'Total PHY proc' 'ofdm_demod' 'front_end'; do
    grep -F "$k" $f | tail -1 | cut -c1-110
  done | awk '!seen[$0]++'
  grep -E 'Statistics std' $f | tail -1 | cut -c1-140
  grep -E '^exit=|Assertion|Segmentation|Illegal|Bus error' $f | cut -c1-160
done
