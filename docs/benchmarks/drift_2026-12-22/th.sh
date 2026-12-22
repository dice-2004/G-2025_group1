#!/bin/bash
# th.sh NODES -> per line: played best err g2move
N=$1
cat th_in.txt | tr '\t' '|' | xargs -P4 -I{} bash -c 'IFS="|" read pos pl bm er <<< "{}"; o=$(G2_PARAMS=vct_pct=0,ts_pct=0 G2_NODES='$N' /home/user/repo/engine/build/g2-test timed renju 600000 1 <<< "$pos" 2>/dev/null | tail -1 | cut -d" " -f1); echo "$pl $bm $er $o"'
