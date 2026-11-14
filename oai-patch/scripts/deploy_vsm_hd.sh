#!/bin/bash
set -euo pipefail
OAI=/opt/oai/openairinterface5g
PATCH=/opt/oai/spacemit-oai-patch/oai-patch
CM="$OAI/openair1/PHY/CODING/CMakeLists.txt"

cp -f "$PATCH/openair1/PHY/CODING/nrLDPC_decoder_spacemit/nrLDPC_llr2bit_rvv.h" \
  "$OAI/openair1/PHY/CODING/nrLDPC_decoder/nrLDPC_llr2bit_rvv.h"

# Enable zvbb for vbrev8 (idempotent)
if grep -q 'rv64gcv_zvl256b_zvbb' "$CM"; then
  echo "cmake already has zvbb"
elif grep -q 'rv64gcv_zvl256b' "$CM"; then
  sed -i 's/-march=rv64gcv_zvl256b/-march=rv64gcv_zvl256b_zvbb/' "$CM"
  echo "patched cmake march += zvbb"
else
  echo "WARN: unexpected march in CMakeLists" >&2
fi
grep -n 'march=rv64' "$CM"

# Reconfigure if flags.make still old
cd "$OAI/cmake_targets/ran_build/build"
if ! grep -q zvbb openair1/PHY/CODING/CMakeFiles/ldpc_spacemit.dir/flags.make 2>/dev/null; then
  echo "re-cmake for new march..."
  cmake "$OAI/cmake_targets/ran_build" >/tmp/cmake_zvbb.log 2>&1 || {
    # fallback: touch and hope ninja re-runs compile options from cache refresh
    cmake . >/tmp/cmake_zvbb2.log 2>&1 || true
  }
fi
grep -n 'march' openair1/PHY/CODING/CMakeFiles/ldpc_spacemit.dir/flags.make | head -5 || true

ninja ldpc_spacemit
echo "BUILD_OK sha=$(sha256sum libldpc_spacemit.so | awk '{print $1}')"
# Confirm zvbb symbol / brev in object
llvm-objdump -d openair1/PHY/CODING/CMakeFiles/ldpc_spacemit.dir/nrLDPC_decoder/nrLDPC_decoder.c.o 2>/dev/null | grep -E 'vbrev8|vsm' | head -10 || \
  objdump -d openair1/PHY/CODING/CMakeFiles/ldpc_spacemit.dir/nrLDPC_decoder/nrLDPC_decoder.c.o 2>/dev/null | grep -E 'vbrev8|vsm\.|vsm ' | head -10 || true

python3 /tmp/run_a100_once.py > /tmp/a100_vsm.txt 2>&1
SPACEMIT_NO_HMP=1 taskset -c 0-7 ./ldpctest -v _spacemit -n 20 -s 0 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5 > /tmp/x100_vsm.txt 2>&1

python3 - <<'PY'
import re, statistics as st, pathlib
def mean_re(t, pat):
    vals = [float(x) for x in re.findall(pat, t)]
    return round(st.mean(vals), 1) if vals else None
for tag, path in [("X100", "/tmp/x100_vsm.txt"), ("A100", "/tmp/a100_vsm.txt")]:
    t = pathlib.Path(path).read_text(errors="replace")
    print(
        tag,
        "decode", mean_re(t, r"Decoding time mean:\s+([0-9.]+) us"),
        "llr2bit", mean_re(t, r"llr2bit:\s+([0-9.]+) us;"),
        "cn", mean_re(t, r"cnProc \(per iteration\):\s+([0-9.]+) us;"),
        "cn2bn", mean_re(t, r"cn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn2cn", mean_re(t, r"bn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;") if False else mean_re(t, r"bn2cnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn", mean_re(t, r"bnProc \(per iteration\):\s+([0-9.]+) us;"),
        "bnPc", mean_re(t, r"bnProcPc\(per iteration\):\s+([0-9.]+) us;"),
    )
print("DONE")
PY
