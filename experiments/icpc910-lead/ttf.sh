#!/bin/bash
# ttf.sh BIN SEED OUT files... : feasibility phase only, time to first feasible
b=$1; s=$2; o=$3; shift 3; : > $o
for f in "$@"; do r=$(SB_NOIMPROVE=1 MERGED_LOG=1 MERGED_SEED=$s taskset -c ${CORE:-0} $b < $f 2>&1 >/dev/null | grep -a "^MERGED n=" ); echo "$(basename $f .in) $s $(sed -E 's/.*n=([0-9]+).*first_feasible_t=([-0-9.]+) src=([^ ]+).*feasible=([01]).*/\1 \2 \3 \4/' <<<"$r")" >> $o; done
