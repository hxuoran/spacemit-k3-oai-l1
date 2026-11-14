#!/bin/bash
# Build vec_o2, vec_o3, and vec256_o3, then verify each against the baseline.
# A compile failure or VERIFY FAIL is recorded. The next variant still runs.
# vec256_o3 is X100-only: this script is the only caller of verify.sh, and that
# call always passes K3_SKIP_A100=1. This script never calls a100_exec.py.
# Default detaches. Marker: /opt/oai/k3_port/T1/T1_DONE
exec </dev/null
export LC_ALL=C
export SPACEMIT_NO_HMP=1

if [[ $# -gt 0 ]]; then
  echo "usage: run_t1.sh" >&2
  exit 2
fi

ROOT=/opt/oai/k3_port
T1=$ROOT/T1
SRC=/opt/oai/openairinterface5g
VERIFY=$ROOT/verify.sh
SCRIPT=$0
if command -v readlink >/dev/null 2>&1; then
  SCRIPT=$(readlink -f "$0" 2>/dev/null || printf '%s' "$0")
fi
DIR=$(dirname "$SCRIPT")

if [[ "${K3_T1_INNER:-}" != "1" ]]; then
  if [[ "$(hostname)" != "k3" ]]; then
    echo "run_t1.sh: hostname=$(hostname) expected k3" >&2
    exit 1
  fi
  mkdir -p "$T1"
  rm -f "$T1/T1_DONE"
  export K3_T1_INNER=1
  setsid nohup bash "$SCRIPT" > "$T1/run_t1.log" 2>&1 &
  echo "detached pid=$! log=$T1/run_t1.log marker=$T1/T1_DONE"
  exit 0
fi

mkdir -p "$T1"
rm -f "$T1/T1_DONE"
lockdir=$T1/run_t1.lockdir
if ! mkdir "$lockdir" 2>/dev/null; then
  oldpid=$(cat "$lockdir/pid" 2>/dev/null || true)
  if [[ -n "${oldpid}" ]] && kill -0 "$oldpid" 2>/dev/null; then
    echo "run_t1.sh: already running pid=${oldpid}" >&2
    exit 1
  fi
  rm -rf "$lockdir"
  mkdir "$lockdir"
fi
echo $$ > "$lockdir/pid"
trap 'rm -rf "$T1/run_t1.lockdir"' EXIT

echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: run_t1.sh"
if [[ "$(hostname)" != "k3" ]]; then
  echo "T1_DONE fail_count=1 hostname=$(hostname) expected k3" > "$T1/T1_DONE"
  sync
  exit 1
fi
if [[ ! -f "$VERIFY" ]] || ! grep -q 'K3_BUILD' "$VERIFY" || ! grep -q 'K3_SKIP_A100' "$VERIFY"; then
  echo "T1_DONE fail_count=1 verify.sh at $VERIFY has no K3_BUILD/K3_SKIP_A100" > "$T1/T1_DONE"
  sync
  exit 1
fi

echo "BEGIN check_simde $(date '+%F %T %Z')"
bash "$DIR/check_simde_rvv.sh" > "$T1/check_simde_rvv.stdout" 2>&1
simde_rc=$?
echo "END check_simde exit=${simde_rc} $(date '+%F %T %Z')"

variants=(vec_o2 vec_o3 vec256_o3)
fails=0
for variant in "${variants[@]}"; do
  echo "BEGIN configure ${variant} $(date '+%F %T %Z')"
  bash "$DIR/configure_vec_build.sh" --foreground "$variant" > "$T1/${variant}.log" 2>&1
  crc=$?
  echo "END configure ${variant} exit=${crc} $(date '+%F %T %Z')"
  {
    echo "configure_exit=${crc}"
    if [[ -f "$T1/${variant}.done" ]]; then
      tail -n 1 "$T1/${variant}.done"
    fi
  } > "$T1/${variant}.status"
  if [[ "$crc" -ne 0 ]]; then
    fails=$((fails + 1))
    continue
  fi

  NEW=$SRC/cmake_targets/ran_build/build_${variant}
  old_last=""
  if [[ -f "$ROOT/LAST_RUNDIR" ]]; then
    old_last=$(cat "$ROOT/LAST_RUNDIR")
  fi
  echo "BEGIN verify ${variant} $(date '+%F %T %Z')"
  if [[ "$variant" == "vec256_o3" ]]; then
    if [[ ! -f "$NEW/X100_ONLY.txt" ]]; then
      echo "verify=REFUSED missing $NEW/X100_ONLY.txt" >> "$T1/${variant}.status"
      echo "END verify ${variant} refused $(date '+%F %T %Z')"
      fails=$((fails + 1))
      continue
    fi
    env K3_BUILD="$NEW" K3_SKIP_A100=1 bash "$VERIFY" "T1_${variant}" --no-build > "$T1/verify_${variant}.stdout" 2>&1
  else
    env -u K3_SKIP_A100 K3_BUILD="$NEW" bash "$VERIFY" "T1_${variant}" --no-build > "$T1/verify_${variant}.stdout" 2>&1
  fi
  vrc=$?
  echo "END verify ${variant} exit=${vrc} $(date '+%F %T %Z')"
  verdict=$(tail -n 1 "$T1/verify_${variant}.stdout" 2>/dev/null || true)
  {
    echo "verify_exit=${vrc}"
    echo "verify_verdict=${verdict}"
  } >> "$T1/${variant}.status"
  new_last=""
  if [[ -f "$ROOT/LAST_RUNDIR" ]]; then
    new_last=$(cat "$ROOT/LAST_RUNDIR")
  fi
  if [[ -n "$new_last" && "$new_last" != "$old_last" ]]; then
    echo "rundir=${new_last}" >> "$T1/${variant}.status"
    if [[ -f "${new_last}/judge.out" ]]; then
      cp -f "${new_last}/judge.out" "$T1/judge_${variant}.txt"
    fi
    if [[ -f "${new_last}/table.tsv" ]]; then
      cp -f "${new_last}/table.tsv" "$T1/table_${variant}.tsv"
    fi
  else
    echo "rundir=unchanged" >> "$T1/${variant}.status"
  fi
  if [[ "$vrc" -ne 0 ]]; then
    fails=$((fails + 1))
  fi
done

base_us() {
  local name=$1 f line
  for f in "$T1/judge_vec_o2.txt" "$T1/judge_vec_o3.txt" "$T1/judge_vec256_o3.txt"; do
    [[ -f "$f" ]] || continue
    line=$(awk -F '\t' -v n="$name" '$1 == n { print $2; exit }' "$f")
    if [[ -n "$line" && "$line" != "-" ]]; then
      printf '%s' "$line"
      return
    fi
  done
}

pair_us() {
  local file=$1 name=$2
  if [[ ! -f "$file" ]]; then
    printf '\t'
    return
  fi
  awk -F '\t' -v n="$name" '
    $1 == n { printf "%s\t%s", $3, $4; found = 1; exit }
    END { if (!found) printf "\t" }
  ' "$file"
}

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: run_t1.sh summary"
  echo "# ratio = current/baseline, copied from judge.out. Thresholds were not changed."
  echo "# Do not cite a row as a speedup when that variant verdict has round1_errors or a non-zero exit."
  printf 'name\tbaseline_us\tvec_o2_us\tvec_o2_ratio\tvec_o3_us\tvec_o3_ratio\tvec256_o3_us\tvec256_o3_ratio\n'
} > "$T1/summary.tsv"

if [[ -f "$ROOT/baseline.tsv" ]]; then
  awk -F '\t' '/^#/ { next } $1 == "name" { next } NF { print $1 }' "$ROOT/baseline.tsv" > "$T1/point_names.txt"
else
  : > "$T1/point_names.txt"
  echo "# baseline.tsv missing; summary has no rows" >> "$T1/summary.tsv"
fi
while IFS= read -r name; do
  [[ -n "$name" ]] || continue
  printf '%s\t%s\t%s\t%s\t%s\n' \
    "$name" \
    "$(base_us "$name")" \
    "$(pair_us "$T1/judge_vec_o2.txt" "$name")" \
    "$(pair_us "$T1/judge_vec_o3.txt" "$name")" \
    "$(pair_us "$T1/judge_vec256_o3.txt" "$name")" \
    >> "$T1/summary.tsv"
done < "$T1/point_names.txt"

{
  echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: run_t1.sh"
  echo "summary=$T1/summary.tsv"
  echo "simde=$T1/simde_rvv.txt"
  echo "simde_exit=${simde_rc}"
  for variant in "${variants[@]}"; do
    echo "---- ${variant} ----"
    if [[ -f "$T1/${variant}.status" ]]; then
      cat "$T1/${variant}.status"
    else
      echo "missing status"
    fi
  done
  echo "T1_DONE fail_count=${fails}"
} > "$T1/T1_DONE"
sync
if [[ "$fails" -eq 0 ]]; then
  exit 0
fi
exit 1
