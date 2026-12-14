#!/bin/bash
# runall.sh NODES PARAMS tag
grep -P '\t\+M' rpv5.tsv | while IFS=$'\t' read id mv ev pv; do echo "$id|$mv|$pv"; done | xargs -P4 -I{} bash -c 'IFS="|" read id mv pv <<< "{}"; G2_NODES='$1' G2_PARAMS='$2' G2_TRPATH="$pv" G2_VERBOSE=1 timeout 400 /home/user/repo/engine/build/g2-test-trace timed renju 60000 1 <<< "$mv" > '$3'_$id.out 2> '$3'_$id.err'
