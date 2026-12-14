#!/bin/bash
# sw2.sh SET NODES "params"... -> mates found by G2 rs (no root solvers), J=2
S=$1; N=$2; shift 2
for P in "$@"; do
  grep -v '^#' $S | cut -f1 | xargs -P${J:-2} -I{} bash -c 'G2_NODES='$N' G2_PARAMS="vct_pct=0,ts_pct=0'${P:+,$P}'" timeout 400 nice -n 5 /home/user/repo/engine/build/g2-test timed renju 60000 1 <<< "{}" 2>/dev/null' | awk -v p="$P" '{if($2>29000)f++; n++} END{printf "%-40s found %d/%d\n", p, f, n}'
done
