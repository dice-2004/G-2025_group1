#!/bin/bash
# vrun.sh FILE MS -> id final_move last_completed_move n_changes
F=$1; T=$2
while IFS=$'\t' read pos id tag; do echo "$pos|$id"; done < $F | xargs -P4 -I{} bash -c 'IFS="|" read pos id <<< "{}"; G2_VERBOSE=1 /home/user/repo/engine/build/g2-test timed renju '$T' 1 <<< "$pos" > /tmp/v_$id.txt 2>&1; fin=$(tail -1 /tmp/v_$id.txt | cut -d" " -f1,2); last=$(grep "^depth" /tmp/v_$id.txt | tail -1 | sed "s/.* pv \([0-9]*,[0-9]*\).*/\1/"); lsc=$(grep "^depth" /tmp/v_$id.txt | tail -1 | awk "{print \$6}"); hist=$(grep "^depth" /tmp/v_$id.txt | sed "s/.* pv \([0-9]*,[0-9]*\).*/\1/" | tr "\n" " "); echo "$id|$fin|$last $lsc|$hist"'
