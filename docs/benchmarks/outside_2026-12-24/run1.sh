#!/bin/bash
f=$1; [ -s ${f%.in}.out ] && exit 0
G2_PV=1 G2_KEEPGAME=1 G2_NODES=1000000 /home/user/work/wt_e4/engine/build/g2-test timed renju 3000 1 < $f 2>/dev/null > ${f%.in}.tmp && mv ${f%.in}.tmp ${f%.in}.out
