#!/bin/bash
# runset.sh <outdir> <listfile of instance paths> <seeds "1 2"> <bin...>: paired runs, 2 at a time
out=$1; list=$2; seeds=$3; shift 3
D=$(dirname $(readlink -f $0))
for inst in $(cat $list); do for sd in $seeds; do for b in "$@"; do echo "$b $inst $out $sd"; done; done; done \
  | xargs -P 2 -L 1 $D/run1.sh
