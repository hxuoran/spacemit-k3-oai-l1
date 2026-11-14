#!/bin/bash
# k3, read-only: when did SSH sessions open since a given time, and what files changed under
# /opt/oai since then? Prints timestamps only (no key fingerprints, no command lines).
exec </dev/null
since=${1:-05:03}
echo "now: $(date +%H:%M:%S)"
echo "ssh logins since $since (time only):"
journalctl -u ssh --since "$since" --no-pager 2>/dev/null | grep 'Accepted' | awk '{print $3}' | tr '\n' ' '
echo
echo "files changed under /opt/oai since $since:"
find /opt/oai -newermt "$(date +%F) $since" -type f 2>/dev/null | head -30
echo "processes named nr_ulsim/nr_dlsim/ninja/cc1 (count): $(pgrep -c 'nr_ulsim|nr_dlsim|ninja|cc1')"
