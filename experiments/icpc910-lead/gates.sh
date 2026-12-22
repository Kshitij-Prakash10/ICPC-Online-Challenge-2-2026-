#!/usr/bin/env bash
# gates.sh BIN BIN_SAN TAG : correctness gates on core 0 (not timed for score)
B=$1; S=$2; G=$3; T=/tmp/claude-0/s/497404932109/scratchpad/tester_robustness; K=/tmp/claude-0/s/497404932109/scratchpad/icpc910
F() { taskset -c 0 python3 $T/fuzz.py "$@"; }
mkdir -p $K/lead/gates; O=$K/lead/gates/$G; mkdir -p $O
{ echo "[exact N<=9]";           F ${G}_ex 910000 150 1 9 '{}' 1 0.3 $B
  echo "[N 10-11 vs optimum]";   F ${G}_g10 911000 25 10 11 '{"MERGED_TL":"1"}' 1 0.3 $B
  echo "[SA path N 4-9]";        F ${G}_ne 912000 40 4 9 '{"SB_NOEXACT":"1","MERGED_TL":"0.6"}' 1 0.3 $B
  echo "[sanitizer N 10-120]";   F ${G}_sa 913000 50 10 120 '{"MERGED_TL":"0.7"}' 1 0.3 $S; } > $O/fuzz.txt 2>&1
{ echo "[deadline interruption]"; i=0
  for tl in 0.02 0.05 0.1 0.15 0.25 0.4 0.7 1.1; do for f in $K/inst/screen/{gain-n500-s322005,stress_deepunlock_n200*,stmt_cost-n500-s3,costhard_n500*,stress_rand_n500*}.in; do [ -f $f ] || continue
    s=$(date +%s.%N); MERGED_TL=$tl taskset -c 0 $B < $f > $O/d.out 2>$O/d.err; rc=$?; e=$(date +%s.%N)
    echo "tl=$tl $(basename $f) rc=$rc wall=$(echo "$e - $s" | bc) $($K/bin/scorer $f $O/d.out | grep -E '^(valid|points)' | tr '\n' ' ')"; done; done; } > $O/deadline.txt 2>&1
echo "issues=$(grep -c ISSUE $O/fuzz.txt) invalid_deadline=$(grep -vc 'valid: yes' $O/deadline.txt)" > $O/summary.txt; cat $O/summary.txt
