#!/bin/bash
# 同じ木の確かめ: g2-test speed の出力から時間・nps を消し、ルートの詰み探索の統計 (tz: の行、時間で打ち切るため揺れる) を除いて書き出す。
# 2 つの版の出力を diff して、手・点・深さ・ノード数が 1 つ残らず一致すれば同じ木。
# usage: bench/speed/verify.sh BIN OUT   (例: verify.sh engine/build/g2-test /tmp/new.txt; diff /tmp/old.txt /tmp/new.txt)
BIN=$1; OUT=$2
D=$(cd "$(dirname "$0")" && pwd); SP=$D/../../engine/tests/speed_positions.txt
norm() { sed -E "s/time +[0-9.]+ ms//; s/, nps [0-9]+//"; }
{
echo "== renju8"; $BIN speed renju 8 < $SP | norm
echo "== pos40 renju8"; $BIN speed renju 8 < $D/positions40.txt | norm
echo "== freestyle8"; $BIN speed freestyle 8 < $SP | norm
echo "== standard7"; $BIN speed standard 7 < $SP | norm
echo "== nodes3M"; G2_NODES=3000000 $BIN speed renju < $D/positions4.txt | norm
} 2>&1 | grep -v "^tz:" > $OUT
