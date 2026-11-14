#!/bin/bash
set -euo pipefail
OAI=/opt/oai/openairinterface5g
PATCH=/opt/oai/spacemit-oai-patch/oai-patch
BN="$OAI/openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_bnProc.h"
HDR_SRC="$PATCH/openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_llr2bit_rvv.h"

cp -f "$HDR_SRC" "$OAI/openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_llr2bit_rvv.h"
python3 "$PATCH/scripts/apply_cnpc_llr2bit_rvv.py" "$OAI" "$PATCH"
grep -n 'llr2bitPacked\|MARKER\|SPACEMIT_RVV llr2bit' "$BN" | head -20

cd "$OAI/cmake_targets/ran_build/build"
ninja ldpc_spacemit
echo "BUILD_OK sha=$(sha256sum libldpc_spacemit.so | awk '{print $1}')"

python3 /tmp/run_a100_once.py > /tmp/a100_packed.txt 2>&1
SPACEMIT_NO_HMP=1 taskset -c 0-7 ./ldpctest -v _spacemit -n 20 -s 0 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5 > /tmp/x100_packed.txt 2>&1

python3 - <<'PY'
import re, statistics as st, pathlib
def mean_re(t, pat):
    vals = [float(x) for x in re.findall(pat, t)]
    return round(st.mean(vals), 1) if vals else None
for tag, path in [("X100", "/tmp/x100_packed.txt"), ("A100", "/tmp/a100_packed.txt")]:
    t = pathlib.Path(path).read_text(errors="replace")
    print(
        tag,
        "decode", mean_re(t, r"Decoding time mean:\s+([0-9.]+) us"),
        "llr2bit", mean_re(t, r"llr2bit:\s+([0-9.]+) us;"),
        "cn", mean_re(t, r"cnProc \(per iteration\):\s+([0-9.]+) us;"),
        "cn2bn", mean_re(t, r"cn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn2cn", mean_re(t, r"bn2cnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn", mean_re(t, r"bnProc \(per iteration\):\s+([0-9.]+) us;"),
        "bnPc", mean_re(t, r"bnProcPc\(per iteration\):\s+([0-9.]+) us;"),
    )
print("DONE")
PY
