#!/bin/bash
# throughput.sh <outfile> <bin...>: ANNEAL_STATS=1 runs (default TL, seed 1) on the N>=300 instances
# of the headroom diag list; binaries must print the ANSTATS line (base: base + counters only)
out=$1; shift
I=/tmp/claude-0/s/497404932109/scratchpad/tester_headroom/inst/sel
for f in corp__local_gain_n500_s5_it corp__local_risk_n500_s9_it corp__rand_n500_s11 corp__zeroout_n500_s11 \
         rel__gain-n500-s322005 rel__mixed-n500-s324005 stmt__collab-n300-s1 stmt__collab-n500-s2 stmt__cost-n300-s1 \
         stmt__cost-n500-s2 stmt__cost-n500-s3 stmt__risk-n500-s1 stmt__risk-n500-s3; do
  for b in "$@"; do echo "$b $f"; done
done | xargs -P 2 -L 1 bash -c 'echo "$(basename $0) $1 $(ANNEAL_STATS=1 MERGED_SEED=1 $0 < '$I'/$1.in 2>&1 >/dev/null | grep ANSTATS)"' >> $out
