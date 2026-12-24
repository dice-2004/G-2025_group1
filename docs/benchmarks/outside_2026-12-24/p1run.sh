#!/bin/bash
# usage: p1run.sh LINE_NO
B=/home/user/work/wt_e4/engine/build/g2-test
L=$(sed -n "${1}p" /home/user/work/p1set.tsv)
P1=$(echo "$L" | cut -f1); P2=$(echo "$L" | cut -f2)
c=$(echo "$P2" | $B timed renju 2820 1 2>/dev/null | tail -1)
w=$(printf '%s\n%s\n' "$P1" "$P2" | G2_KEEPGAME=1 $B timed renju 2820 1 2>/dev/null | tail -2 | tr '\n' '|')
echo "$1	$c	$w"
