#!/bin/bash
# input line: id<TAB>pos<TAB>bestmove  -> id<TAB>move=value(mover view) ...
IFS=$'\t' read id pos best
G=/home/user/work/wt_e4/engine/build/g2-test
c=$(echo "$pos" | $G evalmoves renju | sed 's/.*| //' | tr ' ' '\n' | cut -d= -f1)
c=$(printf "%s\n%s\n" "$c" "$best" | awk 'NF && !s[$0]++')
out="$id"
for m in $c; do
  r=$(printf "x\tX\t%s %s\n" "$pos" "$m" | MS=3000 bash /home/user/work/n2/valp.sh 200000 "")
  v=$(echo "$r" | cut -f4)
  out="$out	$m=$(( -v ))"
done
echo "$out"
