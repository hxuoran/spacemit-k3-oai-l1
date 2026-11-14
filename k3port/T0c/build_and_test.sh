#!/bin/bash
# T0c on k3: patch ulsim.c, build nr_ulsim, check the new -P line and the parser columns.
# Written offline. Do not run on the session machine.
exec </dev/null
export LC_ALL=C
export SPACEMIT_NO_HMP=1
ulimit -c 0

HERE=$(cd "$(dirname "$0")" && pwd)
OAI=/opt/oai/openairinterface5g
BUILD=$OAI/cmake_targets/ran_build/build
ULSIM=$OAI/openair1/SIMULATION/NR_PHY/ulsim.c
PARSE=$(cd "$HERE/.." && pwd)/parse_meas.py
OLD=$HERE/old_ul106_rvv.txt
OUT=$HERE/ul106_rvv_t0c.txt

fail() {
  echo "SELFTEST T0c FAIL: $*"
  sync
  exit 1
}

hn=$(hostname)
[[ "$hn" == "k3" ]] || fail "hostname=$hn expected k3"

[[ -f "$HERE/apply_T0c.py" ]] || fail "missing $HERE/apply_T0c.py"
[[ -f "$PARSE" ]] || fail "missing $PARSE"
[[ -f "$OLD" ]] || fail "missing $OLD"
[[ -f "$ULSIM" ]] || fail "missing $ULSIM"
grep -q 'ofdm_demod_us' "$PARSE" || fail "parse_meas.py has no ofdm_demod_us"
grep -q 'ul_chain_us' "$PARSE" || fail "parse_meas.py has no ul_chain_us"

if pgrep -x nr_ulsim >/dev/null 2>&1 || pgrep -x nr_dlsim >/dev/null 2>&1; then
  fail "nr_ulsim or nr_dlsim already running"
fi

if ! python3 "$HERE/apply_T0c.py" "$ULSIM"; then
  fail "apply_T0c.py failed"
fi

if ! ninja -C "$BUILD" nr_ulsim > "$HERE/ninja_nr_ulsim.log" 2>&1; then
  fail "ninja nr_ulsim failed, see $HERE/ninja_nr_ulsim.log"
fi

cd "$BUILD" || fail "cannot cd $BUILD"
run_cmd=(./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R 106 -r 106 -W 1 -y 1 -z 1 -P --loader.ldpc.shlibversion _spacemit)
{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cores=4-7 cmd: taskset -c 4-7 ${run_cmd[*]}"
} > "$OUT"
timeout 300 taskset -c 4-7 "${run_cmd[@]}" >> "$OUT" 2>&1
rc=$?
echo "exit=$rc" >> "$OUT"
[[ "$rc" -eq 0 ]] || fail "nr_ulsim exit=$rc, see $OUT"
grep -F 'PUSCH test OK' "$OUT" >/dev/null || fail "nr_ulsim did not print PUSCH test OK"

oline=$(grep -F 'gNB OFDM demod + RX rotation' "$OUT" | tail -n 1 | tr -d '\r' || true)
rline=$(grep -F 'Total PHY proc rx' "$OUT" | tail -n 1 | tr -d '\r' || true)
[[ -n "$oline" ]] || fail "output has no gNB OFDM demod + RX rotation line"
[[ -n "$rline" ]] || fail "output has no Total PHY proc rx line"

num=$(printf '%s\n' "$oline" | awk '{
  for (i = 1; i <= NF; i++) if ($i == "us") { print $(i-1); exit }
}')
[[ -n "$num" ]] || fail "could not read the ofdm microsecond field"
awk -v n="$num" 'BEGIN { if (!(n+0 > 0)) exit 1 }' || fail "ofdm value not > 0 ($num)"

trials_of() {
  printf '%s\n' "$1" | grep -oE '\([[:space:]]*[0-9]+[[:space:]]+trials\)' | tail -n 1 | grep -oE '[0-9]+' | head -n 1
}
ot=$(trials_of "$oline")
rt=$(trials_of "$rline")
[[ -n "$ot" && "$ot" == "$rt" && "$ot" -gt 0 ]] || fail "trials ofdm=$ot total_phy_proc_rx=$rt"

python3 "$PARSE" --header > "$HERE/selftest_header.tsv" || fail "parse_meas.py --header failed"
python3 "$PARSE" --row --name ul106_rvv_t0c --cluster x100 --kind ul --exit "$rc" --raw "$OUT" > "$HERE/selftest_new_row.tsv" || fail "parse new output failed"
python3 "$PARSE" --row --name ul106_old --cluster x100 --kind ul --exit 0 --raw "$OLD" > "$HERE/selftest_old_row.tsv" || fail "parse old ul output failed"
python3 "$PARSE" --row --name ul106_old_as_dl --cluster x100 --kind dl --exit 0 --raw "$OLD" > "$HERE/selftest_old_dl_row.tsv" || fail "parse old output as dl failed"

reason=$(python3 - "$HERE/selftest_header.tsv" "$HERE/selftest_new_row.tsv" "$HERE/selftest_old_row.tsv" "$HERE/selftest_old_dl_row.tsv" "$num" <<'PY'
import sys
from decimal import Decimal, InvalidOperation

if len(sys.argv) != 6:
    print("checker argv")
    sys.exit(1)
_, header_path, new_path, old_path, old_dl_path, raw_num = sys.argv
raw_num = raw_num.strip()

def load(path):
    text = open(path, encoding="utf-8").read().strip("\r\n")
    if text == "":
        return []
    return text.split("\t")

def die(msg):
    print(msg)
    sys.exit(1)

header = load(header_path)
new = load(new_path)
old = load(old_path)
old_dl = load(old_dl_path)
need = [
    "ofdm_demod_us",
    "ul_chain_us",
    "compare_us",
    "total_phy_proc_rx_us",
    "round1_errors",
    "round1_trials",
]
missing = [name for name in need if name not in header]
if missing:
    die("header missing " + ",".join(missing))
if header[-3:] != ["compare_us", "ofdm_demod_us", "ul_chain_us"]:
    die("header tail changed: " + ",".join(header[-3:]))
if not (len(header) == len(new) == len(old) == len(old_dl) and len(header) == 19):
    die("column counts header/new/old/old_dl=%d/%d/%d/%d" % (len(header), len(new), len(old), len(old_dl)))

def col(row, name):
    i = header.index(name)
    if i >= len(row):
        return ""
    return row[i]

errs = []
if col(old, "ofdm_demod_us") != "" or col(old, "ul_chain_us") != "":
    errs.append("old ul row filled ofdm=%r ul_chain=%r" % (col(old, "ofdm_demod_us"), col(old, "ul_chain_us")))
if col(old, "total_phy_proc_rx_us") != "3014.32" or col(old, "compare_us") != "3014.32":
    errs.append("old ul total/compare=%r/%r" % (col(old, "total_phy_proc_rx_us"), col(old, "compare_us")))
if col(old, "round1_errors") != "0" or col(old, "round1_trials") != "100":
    errs.append("old ul round1=%r/%r" % (col(old, "round1_errors"), col(old, "round1_trials")))
if col(old_dl, "ofdm_demod_us") != "" or col(old_dl, "ul_chain_us") != "" or col(old_dl, "compare_us") != "":
    errs.append(
        "old file as dl ofdm=%r ul_chain=%r compare=%r"
        % (col(old_dl, "ofdm_demod_us"), col(old_dl, "ul_chain_us"), col(old_dl, "compare_us"))
    )
if col(old_dl, "total_phy_proc_rx_us") != "3014.32":
    errs.append("old file as dl total=%r" % (col(old_dl, "total_phy_proc_rx_us"),))
if col(new, "compare_us") == "" or col(new, "compare_us") != col(new, "total_phy_proc_rx_us"):
    errs.append("new compare_us=%r total=%r" % (col(new, "compare_us"), col(new, "total_phy_proc_rx_us")))
if col(new, "ofdm_demod_us") != raw_num:
    errs.append("parsed ofdm %r != raw %r" % (col(new, "ofdm_demod_us"), raw_num))
try:
    odn = Decimal(col(new, "ofdm_demod_us"))
    tot = Decimal(col(new, "total_phy_proc_rx_us"))
except InvalidOperation:
    errs.append("non-numeric new ofdm/total")
    odn = None
if odn is not None and odn <= 0:
    errs.append("ofdm_demod_us=%s" % col(new, "ofdm_demod_us"))
if odn is not None:
    expect = format(tot + odn, "f")
    if col(new, "ul_chain_us") != expect:
        errs.append("ul_chain_us %r != %r" % (col(new, "ul_chain_us"), expect))
if errs:
    die("; ".join(errs))
sys.exit(0)
PY
)
pyrc=$?
[[ "$pyrc" -eq 0 ]] || fail "parse check: ${reason:-python failed}"

sync
echo "SELFTEST T0c PASS"
exit 0
