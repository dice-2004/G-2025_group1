#!/bin/bash
# one.sh PARAMS NODES < line(id pos good bad) -> id move result
IFS=$'\t' read id pos good bad
m=$(echo "$pos" | G2_NODES=$2 G2_PARAMS="$1" /home/user/work/wt_e4/engine/build/g2-test timed renju ${MS:-20000} 2>/dev/null | awk '$NF=="search"{print $1}')
r=0; [ "$m" = "$good" ] && r=1; [ "$m" = "$bad" ] && r=-1
echo -e "$id\t$m\t$r"
