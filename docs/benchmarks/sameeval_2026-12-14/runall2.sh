#!/bin/bash
# runall2.sh RPV NODES PARAMS OUTDIR : G2 trace along Rapfi PV for each +M line (file names = line number)
awk -F'\t' '$3 ~ /^\+M/ {print NR"|"$2"|"$4}' $1 | xargs -P${J:-3} -I{} bash -c 'IFS="|" read id mv pv <<< "{}"; G2_NODES='$2' G2_PARAMS="vct_pct=0,ts_pct=0'${3:+,$3}'" G2_TRPATH="$pv" G2_VERBOSE=1 timeout 400 nice -n 5 /home/user/repo/engine/build/g2-test-trace timed renju 60000 1 <<< "$mv" > '$4'/$id.out 2> '$4'/$id.err'
