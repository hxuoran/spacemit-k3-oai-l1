#!/bin/bash
# k3: put the current OAI working tree under a branch so every porting task is one revertable
# commit. Step "show" only lists; step "commit" backs up outside the repo, then branches and
# commits. Nothing is deleted or reset.
exec </dev/null
S=/opt/oai/openairinterface5g
K=/opt/oai/k3_port
cd $S || exit 1
case "$1" in
show)
  echo "branch: $(git branch --show-current)  head: $(git log --oneline -1 | cut -c1-80)"
  git status --short | cut -c1-160
  ;;
commit)
  mkdir -p $K/backup
  ts=$(date +%Y%m%d_%H%M%S)
  git diff > $K/backup/pre_k3port_$ts.diff
  git ls-files --others --exclude-standard > $K/backup/pre_k3port_untracked_$ts.list
  tar czf $K/backup/pre_k3port_untracked_$ts.tgz -T $K/backup/pre_k3port_untracked_$ts.list
  ls -l $K/backup | cut -c1-120
  # backups made by our patch scripts stay local and out of the history
  grep -qxF '*.orig_k3' .git/info/exclude 2>/dev/null || echo '*.orig_k3' >> .git/info/exclude
  git checkout -b k3-port || exit 1
  git add -A
  git -c user.name=k3-port -c user.email=k3-port@k3.local commit -q -m "k3 baseline 2026-11-14: RVV LDPC (libldpc_spacemit), HMP helper, riscv64 fixes for oai_dfts.c and segment encoder bit packing" || exit 1
  echo "branch: $(git branch --show-current)"
  git log --oneline -2 | cut -c1-120
  git show --stat --oneline HEAD | tail -30 | cut -c1-140
  echo "status lines left: $(git status --short | wc -l)"
  ;;
*) echo "usage: $0 show|commit"; exit 2 ;;
esac
