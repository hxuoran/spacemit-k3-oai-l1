#!/bin/bash
# k3 regression harness. Usage: verify.sh <name> [--set-baseline] [--no-build]
# Optional, for a negative check only: --break-point <matrix name> --break-suffix <suffix>
# Does not modify OAI sources. Build is skipped when <name> is baseline or --no-build is set.
# Detach with: (setsid nohup bash verify.sh <name> >log 2>&1 &)
# Completion marker: /opt/oai/k3_port/VERIFY_DONE (removed at start) and <rundir>/DONE
# Env: K3_BUILD overrides the build directory below when set and non-empty.
#      K3_SKIP_A100=1 skips the three A100 points and expects 9 table rows (vec256_o3).
#      K3_DFTS_SUFFIX=<suffix> adds --loader.dfts.shlibversion <suffix> to every point
#      (e.g. _spacemit). Unset or empty: the stock libdfts.so, as before. Judge is unchanged.
exec </dev/null
export LC_ALL=C
export SPACEMIT_NO_HMP=1
ulimit -c 0

ROOT=/opt/oai/k3_port
BUILD=${K3_BUILD:-/opt/oai/openairinterface5g/cmake_targets/ran_build/build}
A100_EXEC=/opt/oai/k3_tests/a100_exec.py
PARSE=$ROOT/parse_meas.py

ORIG_ARGS="$*"
NAME=""
SET_BASELINE=0
NO_BUILD=0
BREAK_POINT=""
BREAK_SUFFIX=""
RUNDIR=""

fail() {
  local line="VERIFY ${NAME:-?} FAIL: $*"
  echo "$line"
  if [[ -n "${RUNDIR}" ]]; then
    echo "$line" > "$RUNDIR/DONE"
    echo "$RUNDIR" > "$ROOT/LAST_RUNDIR"
  fi
  mkdir -p "$ROOT"
  echo "$line" > "$ROOT/VERIFY_DONE"
  sync
  exit 1
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --set-baseline) SET_BASELINE=1; shift ;;
    --no-build) NO_BUILD=1; shift ;;
    --break-point)
      [[ $# -ge 2 ]] || fail "--break-point needs a value"
      BREAK_POINT=$2
      shift 2
      ;;
    --break-suffix)
      [[ $# -ge 2 ]] || fail "--break-suffix needs a value"
      BREAK_SUFFIX=$2
      shift 2
      ;;
    -*)
      fail "unknown option $1"
      ;;
    *)
      [[ -z "$NAME" ]] || fail "extra argument $1"
      NAME=$1
      shift
      ;;
  esac
done

[[ -n "$NAME" ]] || fail "usage: verify.sh <name> [--set-baseline] [--no-build]"
[[ "$NAME" =~ ^[A-Za-z0-9_.-]+$ ]] || fail "bad name $NAME"
if [[ -n "$BREAK_POINT" || -n "$BREAK_SUFFIX" ]]; then
  [[ -n "$BREAK_POINT" && -n "$BREAK_SUFFIX" ]] || fail "need both --break-point and --break-suffix"
  [[ "$BREAK_SUFFIX" =~ ^[A-Za-z0-9_.-]+$ ]] || fail "bad break suffix"
fi

hn=$(hostname)
[[ "$hn" == "k3" ]] || fail "hostname=$hn expected k3"

DFTS_ARGS=()
if [[ -n "${K3_DFTS_SUFFIX:-}" ]]; then
  [[ "$K3_DFTS_SUFFIX" =~ ^[A-Za-z0-9_.-]+$ ]] || fail "bad K3_DFTS_SUFFIX"
  [[ -f "$BUILD/libdfts${K3_DFTS_SUFFIX}.so" ]] || fail "missing $BUILD/libdfts${K3_DFTS_SUFFIX}.so"
  DFTS_ARGS=(--loader.dfts.shlibversion "$K3_DFTS_SUFFIX")
fi

mkdir -p "$ROOT/results"
rm -f "$ROOT/VERIFY_DONE"
ts=$(date +%Y%m%d_%H%M%S)
RUNDIR=$ROOT/results/${ts}_${NAME}
while [[ -e "$RUNDIR" ]]; do
  sleep 1
  ts=$(date +%Y%m%d_%H%M%S)
  RUNDIR=$ROOT/results/${ts}_${NAME}
done
mkdir -p "$RUNDIR"
exec 2>>"$RUNDIR/verify.err"

if command -v flock >/dev/null 2>&1; then
  exec 9>"$ROOT/verify.lock"
  flock -n 9 || fail "another verify.sh is running"
fi

if pgrep -x nr_ulsim >/dev/null 2>&1 || pgrep -x nr_dlsim >/dev/null 2>&1; then
  fail "nr_ulsim or nr_dlsim already running"
fi

echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: verify.sh ${ORIG_ARGS}" > "$RUNDIR/META.txt"
echo "# build=${BUILD}" >> "$RUNDIR/META.txt"
echo "# K3_DFTS_SUFFIX=${K3_DFTS_SUFFIX:-<stock libdfts.so>}" >> "$RUNDIR/META.txt"
if [[ "${K3_SKIP_A100:-}" == "1" ]]; then
  echo "# K3_SKIP_A100=1" >> "$RUNDIR/META.txt"
else
  echo "# K3_SKIP_A100=${K3_SKIP_A100-<unset>}" >> "$RUNDIR/META.txt"
fi
{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: verify.sh ${ORIG_ARGS}"
  python3 "$PARSE" --header
} > "$RUNDIR/table.tsv"

# Points that pass --loader.ldpc.shlibversion. simde and dlsim do not.
LDPC_POINTS="ul51_rvv ul106_rvv ul273_rvv ul51_rvv_c4 ul106_rvv_c4 ul273_rvv_c4 ul51_rvv_a100 ul106_rvv_a100 ul273_rvv_a100"
if [[ -n "$BREAK_POINT" ]]; then
  ok=0
  for p in $LDPC_POINTS; do
    [[ "$p" == "$BREAK_POINT" ]] && ok=1
  done
  [[ "$ok" -eq 1 ]] || fail "break-point $BREAK_POINT is not an LDPC matrix point"
fi

suffix_for() {
  if [[ -n "$BREAK_POINT" && "$1" == "$BREAK_POINT" ]]; then
    printf '%s\n' "$BREAK_SUFFIX"
  else
    printf '%s\n' "_spacemit"
  fi
}

if [[ "$NAME" != "baseline" && "$NO_BUILD" -eq 0 ]]; then
  echo "$(date '+%T') ninja $NAME" >> "$ROOT/progress.txt"
  if ! ninja -C "$BUILD" nr_ulsim nr_dlsim ldpctest ldpc ldpc_orig ldpc_spacemit dfts > "$RUNDIR/build.log" 2>&1; then
    fail "ninja build failed, see $RUNDIR/build.log"
  fi
fi

selftest=$ROOT/selftest/${NAME}.sh
if [[ -f "$selftest" ]]; then
  echo "$(date '+%T') selftest $NAME" >> "$ROOT/progress.txt"
  bash "$selftest" > "$RUNDIR/selftest.log" 2>&1
  rc=$?
  [[ "$rc" -eq 0 ]] || fail "selftest ${NAME}.sh exit=$rc"
fi

cd "$BUILD" || fail "cannot cd $BUILD"

run_point() {
  local name=$1
  local cluster=$2
  local kind=$3
  shift 3
  local tmo=300
  local coredesc="4-7"
  local -a prefix
  if [[ "$cluster" == "a100" ]]; then
    tmo=600
    coredesc="8-11 (A100, via a100_exec.py)"
    prefix=(python3 "$A100_EXEC" 8-11)
  else
    prefix=(taskset -c 4-7)
  fi
  set -- "$@" "${DFTS_ARGS[@]}"
  local show="$*"
  local out="$RUNDIR/${name}.txt"
  echo "$(date '+%T') start ${NAME} ${name}" >> "$ROOT/progress.txt"
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cores=${coredesc} cmd: ${show}" > "$out"
  timeout "$tmo" "${prefix[@]}" "$@" >> "$out" 2>&1
  local rc=$?
  echo "exit=$rc" >> "$out"
  echo "$(date '+%T') done ${NAME} ${name} exit=$rc" >> "$ROOT/progress.txt"
  python3 "$PARSE" --row --name "$name" --cluster "$cluster" --kind "$kind" --exit "$rc" --raw "$out" >> "$RUNDIR/table.tsv"
}

run_ul_rvv() {
  local name=$1
  local prb=$2
  local cluster=$3
  shift 3
  local suf
  suf=$(suffix_for "$name")
  run_point "$name" "$cluster" ul \
    ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R "$prb" -r "$prb" -W 1 -y 1 -z 1 "$@" -P \
    --loader.ldpc.shlibversion "$suf"
}

run_ul_rvv ul51_rvv 51 x100
run_ul_rvv ul106_rvv 106 x100
run_ul_rvv ul273_rvv 273 x100
run_ul_rvv ul51_rvv_c4 51 x100 -C 4
run_ul_rvv ul106_rvv_c4 106 x100 -C 4
run_ul_rvv ul273_rvv_c4 273 x100 -C 4
run_point ul106_simde x100 ul ./nr_ulsim -n 100 -s 25 -S 25.2 -m 16 -R 106 -r 106 -W 1 -y 1 -z 1 -P
run_point dl106 x100 dl ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R 106 -b 106 -x 1 -y 1 -z 1 -P
run_point dl273 x100 dl ./nr_dlsim -n 100 -s 25 -S 25.2 -e 16 -R 273 -b 273 -x 1 -y 1 -z 1 -P
expect_n=12
if [[ "${K3_SKIP_A100:-}" == "1" ]]; then
  echo "$(date '+%T') skip A100 points (K3_SKIP_A100=1)" >> "$ROOT/progress.txt"
  expect_n=9
else
  run_ul_rvv ul51_rvv_a100 51 a100
  run_ul_rvv ul106_rvv_a100 106 a100
  run_ul_rvv ul273_rvv_a100 273 a100
fi

npoints=$(awk 'BEGIN{n=0} /^#/ {next} /^name[[:space:]]/ {next} NF{n++} END{print n+0}' "$RUNDIR/table.tsv")
[[ "$npoints" -eq "$expect_n" ]] || fail "table has ${npoints} points, expected ${expect_n}"

judge_args=(--judge --table "$RUNDIR/table.tsv" --baseline "$ROOT/baseline.tsv" --job-name "$NAME")
if [[ "$SET_BASELINE" -eq 1 ]]; then
  judge_args+=(--set-baseline)
fi
python3 "$PARSE" "${judge_args[@]}" > "$RUNDIR/judge.out"
if ! tail -n 1 "$RUNDIR/judge.out" | grep -q '^VERIFY '; then
  echo "VERIFY ${NAME} FAIL: judge produced no verdict" >> "$RUNDIR/judge.out"
fi
cat "$RUNDIR/judge.out"
verdict=$(tail -n 1 "$RUNDIR/judge.out")
echo "$verdict" > "$RUNDIR/DONE"
echo "$verdict" > "$ROOT/VERIFY_DONE"
echo "$RUNDIR" > "$ROOT/LAST_RUNDIR"
if [[ "$verdict" == "VERIFY ${NAME} PASS" ]]; then
  if [[ "$SET_BASELINE" -eq 1 ]]; then
    cp -f "$RUNDIR/table.tsv" "$ROOT/baseline.tsv"
  fi
  sync
  exit 0
fi
sync
exit 1
