#!/bin/bash
# $1 fam $2 n $3 seed $4 budget-multiplier
# Writes $D/hold/<fam>-n<N>-s<seed>-m<mult>.in with B = mult * (cheapest cost found by a 4 s FB_COSTMIN probe of $D/base)
D=${D:-.}
f=$D/hold/$1-n$2-s$3-m$4.in
python3 $(dirname $0)/gen.py $1 $2 $3 > $f.tmp
ex=$(FB_COSTMIN=1 MERGED_TL=4 $D/base < $f.tmp 2>&1 | grep COSTMIN | sed 's/.*excess=\([0-9.]*\).*/\1/')
B=$(python3 -c "c=round($ex/100)+1; print(int(c*$4)+1)")
{ head -1 $f.tmp | awk -v b=$B '{print $1, $2, b}'; tail -n +2 $f.tmp; } > $f; rm $f.tmp
