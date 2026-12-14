#!/bin/bash
# sweep.sh NODES "params1" "params2" ...  -> mates found (no root solvers) on Rapfi-mate positions of wk1
N=$1; shift
for P in "$@"; do
  grep -P '\t\+M' rpv5.tsv | cut -f2 | xargs -P4 -I{} bash -c 'G2_NODES='$N' G2_PARAMS="vct_pct=0,ts_pct=0'${P:+,$P}'" timeout 400 /home/user/repo/engine/build/g2-test timed renju 60000 1 <<< "{}" 2>/dev/null' | awk -v p="$P" '{if($2>29000)f++; n++} END{printf "%-45s found %d/%d\n", p, f, n}'
done
