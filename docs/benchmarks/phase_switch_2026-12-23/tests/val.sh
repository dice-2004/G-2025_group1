#!/bin/bash
# val.sh NODES < "id grp pos" -> id grp move value(for side to move at pos) tag nforced
IFS=$'\t' read id g pos
p="$pos"; sgn=1; k=0; first=""
while :; do
  o=$(echo "$p" | G2_NODES=$1 /home/user/work/wt_e4/engine/build/g2-test timed renju ${MS:-20000} 2>/dev/null | awk 'NF>=5' | tail -1)
  set -- $1 $o; m=$2; v=$3; t=${@: -1}
  [ -z "$first" ] && first=$m
  if { [ "$t" = "block-five" ] || [ "$t" = "only-move" ]; } && [ $k -lt 4 ]; then p="$p $m"; sgn=$((-sgn)); k=$((k+1)); continue; fi
  break
done
echo -e "$id\t$g\t$first\t$((sgn*v))\t$t\t$k"
