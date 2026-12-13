#!/bin/bash
# usage: bench/tablegap_check.sh "G2_PARAMS" [nodes]  誤り 24 (2 列目 = 表あり Rapfi の手、3 列目 = G2 と表なし Rapfi の手) で表ありの手を選ぶ数と、3 者一致 72 で同じ手を保つ数 (設計スレッド 16.90)
# usage: sa.sh "params" [nodes] -> S: picks R / picks G ; A: picks R
P=$1; N=${2:-1000000}
for set in S24 A72; do
cut -f1 bench/puzzles/tablegap_$( [ $set = S24 ] && echo s24 || echo a72 )_renju.tsv > /tmp/sa_$set.$$
G2_NODES=$N G2_PARAMS="$P" nice engine/build/g2-test timed renju 60000 1 < /tmp/sa_$set.$$ 2>/dev/null | grep -E "^[0-9]+,[0-9]+ " | awk '{print $1}' > /tmp/sa_mv.$$
paste bench/puzzles/tablegap_$( [ $set = S24 ] && echo s24 || echo a72 )_renju.tsv /tmp/sa_mv.$$ | awk -F'\t' -v s=$set '{if($4==$2)r++; if($4==$3)g++} END{printf "%s R %d G %d / %d  ", s, r, g, NR}'
done; echo; rm -f /tmp/sa_*.$$
