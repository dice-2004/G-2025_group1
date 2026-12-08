#!/bin/bash
# 探索の命令数 (valgrind callgrind)。6 局面・深さ 8・ルートの詰み探索なしの回から、起動だけの回 (パターン表の作成など) を引く。
# 時間は他の仕事で ±5〜20% ぶれるので、小さな差は命令数で比べる。対戦を回しているときは nice -n 19 を付ける。
# usage: bench/speed/ir.sh BIN [posfile] [depth]
BIN=$1; D=$(cd "$(dirname "$0")" && pwd); POS=${2:-$D/positions6.txt}; DEP=${3:-8}
cg() { G2_PARAMS=ts_pct=0 valgrind --tool=callgrind --callgrind-out-file=/dev/null $BIN speed renju $DEP < $1 2>&1 | grep 'refs:' | awk '{print $NF}' | tr -d ,; }
t=$(cg $POS); s=$(cg /dev/null)
echo "$(basename $BIN) search_Ir $((t - s))"
