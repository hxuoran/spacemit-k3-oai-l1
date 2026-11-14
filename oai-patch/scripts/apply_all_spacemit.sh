#!/bin/bash
# Apply all SpacemiT LDPC RVV patches (cn + bn + mPass) onto an OAI tree.
set -euo pipefail
OAI=${1:-/opt/oai/openairinterface5g}
PATCH=${2:-/opt/oai/spacemit-oai-patch}
python3 "$PATCH/scripts/apply_spacemit_ldpc_patch.py" "$OAI" "$PATCH"
python3 "$PATCH/scripts/apply_bnproc_rvv.py" "$OAI" "$PATCH"
python3 "$PATCH/scripts/apply_mpass_rvv.py" "$OAI" "$PATCH"
python3 "$PATCH/scripts/apply_cnpc_llr2bit_rvv.py" "$OAI" "$PATCH"
echo "ALL_PATCHES_OK"
