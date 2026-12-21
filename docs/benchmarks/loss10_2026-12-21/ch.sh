#!/bin/bash
# ch.sh NODES -> id side g r val_g val_r (child values from root side, G2 search of each child)
N=$1
while IFS=$'\t' read pos id tag; do IFS='|' read s g r rest <<< "$tag"; echo "$pos|$id|$g|$r"; done < /home/user/diag/t10/d62.txt | xargs -P4 -I{} bash -c 'IFS="|" read pos id g r <<< "{}"; a=$(G2_PARAMS=vct_pct=0,ts_pct=0 G2_NODES='$N' /home/user/repo/engine/build/g2-test timed renju 600000 1 <<< "$pos $g" 2>/dev/null | tail -1 | awk "{print \$2}"); b=$(G2_PARAMS=vct_pct=0,ts_pct=0 G2_NODES='$N' /home/user/repo/engine/build/g2-test timed renju 600000 1 <<< "$pos $r" 2>/dev/null | tail -1 | awk "{print \$2}"); echo "$id $g $r $((-a)) $((-b))"'
