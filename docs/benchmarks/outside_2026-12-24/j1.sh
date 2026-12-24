#!/bin/bash
L=$(sed -n "${1}p" /home/user/work/p2/judge.in); T=$(echo "$L"|cut -f1); P=$(echo "$L"|cut -f2)
B=/home/user/work/wt_e4/engine/build/g2-test
a=$(echo "$P" | G2_NODES=1000000 $B timed renju 3000 1 2>/dev/null | tail -1)
b=$(echo "$P" | G2_NODES=10000000 $B timed renju 20000 1 2>/dev/null | tail -1)
echo "$1	$T	$a	$b"
