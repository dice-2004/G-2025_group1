#!/bin/bash
# rd.sh NODES -> per position RD dump files rd_<id>.txt (root solvers off)
N=$1
while IFS=$'\t' read pos id tag; do echo "$pos|$id"; done < /home/user/diag/t10/d62.txt | xargs -P4 -I{} bash -c 'IFS="|" read pos id <<< "{}"; G2_PARAMS=vct_pct=0,ts_pct=0 G2_NODES='$N' /home/user/repo/engine/build/g2-test-rdump timed renju 600000 1 <<< "$pos" > rd'$N'_${id/\#/_}.txt 2>&1'
