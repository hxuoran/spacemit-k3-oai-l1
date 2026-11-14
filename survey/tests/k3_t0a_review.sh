#!/bin/bash
# k3, read-only: collect what the delegated T0a run left behind, for review.
exec </dev/null
K=/opt/oai/k3_port
cd $K || exit 1
for f in T0A_DONE VERIFY_DONE LAST_RUNDIR results/t0a_driver.log results/t0a_rundirs.txt results/git_head.txt results/git_status_after.txt \
         results/t0a_run1.stdout results/t0a_run2.stdout results/t0a_run3.stdout results/t0a_failcheck.stdout \
         results/t0a_run1.exit results/t0a_run2.exit results/t0a_run3.exit results/t0a_failcheck.exit progress.txt baseline.tsv; do
  echo "=== $f"; cut -c1-260 $f 2>&1 | head -60
done
for d in results/2026*; do
  echo "=== $d"; ls $d | tr '\n' ' '; echo
  echo "--- verify.err"; head -20 $d/verify.err 2>/dev/null | cut -c1-200
  echo "--- judge.out"; head -30 $d/judge.out 2>/dev/null | cut -c1-200
done
echo "=== sessions"; who | awk '{print $1, $2, $3, $4}'
echo "=== leftover processes of the harness (names only)"; pgrep -l 'verify|run_t0a|nr_ulsim|nr_dlsim|sleep' | awk '{print $2}' | sort | uniq -c
