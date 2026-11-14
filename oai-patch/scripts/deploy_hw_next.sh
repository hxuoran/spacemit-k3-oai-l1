#!/bin/bash
set -euo pipefail
OAI=/opt/oai/openairinterface5g
PATCH=/opt/oai/spacemit-oai-patch/oai-patch
SRC="$PATCH/openair1/PHY/CODING/nrLDPC_decoder_spacemit"
DST="$OAI/openair1/PHY/CODING/nrLDPC_decoder"
for f in nrLDPC_cnProc_rvv.h nrLDPC_bnProc_rvv.h nrLDPC_mPass_rvv.h; do
  cp -f "$SRC/$f" "$DST/$f"
  echo "installed $f"
done
cd "$OAI/cmake_targets/ran_build/build"
ninja ldpc_spacemit
echo "BUILD_OK $(sha256sum libldpc_spacemit.so | awk '{print $1}')"

if [ ! -f /tmp/run_a100_once.py ]; then
  cat >/tmp/run_a100_once.py <<'PY'
#!/usr/bin/env python3
import os, pathlib, subprocess
os.chdir("/opt/oai/openairinterface5g/cmake_targets/ran_build/build")
pathlib.Path("/proc/set_ai_thread").write_text(str(os.getpid()))
raise SystemExit(subprocess.call([
  "taskset","-c","8-15","./ldpctest","-v","_spacemit","-n","20","-s","0","-S","1",
  "-t","0.2","-l","8448","-r","1","-d","3","-i","5"]))
PY
fi

python3 /tmp/run_a100_once.py > /tmp/a100_next.txt 2>&1
SPACEMIT_NO_HMP=1 taskset -c 0-7 ./ldpctest -v _spacemit -n 20 -s 0 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5 > /tmp/x100_next.txt 2>&1

python3 - <<'PY'
import re, statistics as st, pathlib
def m(t,p):
  v=[float(x) for x in re.findall(p,t)]
  return round(st.mean(v),1) if v else None
for tag,path in [("X100","/tmp/x100_next.txt"),("A100","/tmp/a100_next.txt")]:
  t=pathlib.Path(path).read_text(errors="replace")
  print(tag,"decode",m(t,r"Decoding time mean:\s+([0-9.]+) us"),
        "cn",m(t,r"cnProc \(per iteration\):\s+([0-9.]+) us;"),
        "cn2bn",m(t,r"cn2bnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn2cn",m(t,r"bn2cnProcBuf \(per iteration\):\s+([0-9.]+) us;"),
        "bn",m(t,r"bnProc \(per iteration\):\s+([0-9.]+) us;"),
        "bnPc",m(t,r"bnProcPc\(per iteration\):\s+([0-9.]+) us;"),
        "llr2bit",m(t,r"llr2bit:\s+([0-9.]+) us;"))
print("DONE")
PY

# high SNR smoke
SPACEMIT_NO_HMP=1 taskset -c 0-7 ./ldpctest -v _spacemit -n 40 -s 2.8 -S 1 -t 0.2 -l 8448 -r 1 -d 3 -i 5 2>&1 | grep -E 'SNR .*BLER|Decoding time mean' | head -12
