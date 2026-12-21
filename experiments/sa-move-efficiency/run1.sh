#!/bin/bash
# run1.sh <binary> <instance.in> <outdir> <seed>: one default-TL run, scored with /tmp/af/scorer
# appends "tag,instance,seed,valid,points,wall" to <outdir>/results.csv
bin=$1; inst=$2; out=$3; seed=$4
tag=$(basename $bin); b=$(basename $inst .in)
mkdir -p $out/$tag
o=$out/$tag/$b.s$seed.out
s=$(date +%s%N)
MERGED_SEED=$seed $bin < $inst > $o 2> $o.err
e=$(date +%s%N)
sc=$(/tmp/af/scorer $inst $o 2>&1)
valid=$(echo "$sc" | grep -c '^valid: yes')
pts=$(echo "$sc" | sed -n 's/^points: //p'); [ -z "$pts" ] && pts=0
echo "$tag,$b,$seed,$valid,$pts,$(( (e - s) / 1000000 ))" >> $out/results.csv
