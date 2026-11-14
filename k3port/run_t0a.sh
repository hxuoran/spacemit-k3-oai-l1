#!/bin/bash
# Run the T0a acceptance sequence on k3: three baseline verifies, then one injected failure.
# Detach with: (setsid nohup bash /opt/oai/k3_port/run_t0a.sh > /opt/oai/k3_port/results/t0a_driver.log 2>&1 &)
# Completion marker: /opt/oai/k3_port/T0A_DONE (removed at start).
exec </dev/null
export LC_ALL=C

ROOT=/opt/oai/k3_port
RES=$ROOT/results
S=/opt/oai/openairinterface5g

mkdir -p "$RES"
rm -f "$ROOT/T0A_DONE"
: > "$ROOT/progress.txt"
: > "$RES/t0a_rundirs.txt"

if [[ "$(hostname)" != "k3" ]]; then
  echo "T0A_DONE hostname=$(hostname) expected k3" > "$ROOT/T0A_DONE"
  exit 1
fi

cd "$S" || exit 1
git status --short > "$RES/git_status_before.txt"
git rev-parse HEAD > "$RES/git_head.txt"
if [[ -s "$RES/git_status_before.txt" ]]; then
  echo "T0A_DONE OAI tree dirty, not running" > "$ROOT/T0A_DONE"
  exit 1
fi

echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: run_t0a.sh"

run() {
  local tag=$1
  shift
  echo "BEGIN $tag $(date '+%F %T %Z')"
  bash "$ROOT/verify.sh" "$@" > "$RES/${tag}.stdout"
  local rc=$?
  echo "$rc" > "$RES/${tag}.exit"
  if [[ -f "$ROOT/LAST_RUNDIR" ]]; then
    echo "$tag $(cat "$ROOT/LAST_RUNDIR")" >> "$RES/t0a_rundirs.txt"
  fi
  echo "END $tag exit=$rc $(date '+%F %T %Z')"
  tail -n 1 "$RES/${tag}.stdout"
}

run t0a_run1 baseline --set-baseline
run t0a_run2 baseline
run t0a_run3 baseline
run t0a_failcheck breakcheck --no-build --break-point ul51_rvv --break-suffix _nosuchlib

python3 "$ROOT/parse_meas.py" --repeat "$RES/t0a_rundirs.txt" > "$RES/t0a_repeat.tsv"
echo "--- repeat ---"
cat "$RES/t0a_repeat.tsv"

cd "$S" || exit 1
{
  echo "HEAD $(git rev-parse HEAD)"
  echo "BRANCH $(git branch --show-current)"
  echo "STATUS"
  git status --short
} > "$RES/git_status_after.txt"

{
  echo "T0A_DONE $(date '+%F %T %Z')"
  for t in t0a_run1 t0a_run2 t0a_run3 t0a_failcheck; do
    printf '%s ' "$t"
    tail -n 1 "$RES/${t}.stdout" 2>/dev/null || echo MISSING
  done
} > "$ROOT/T0A_DONE"
sync
