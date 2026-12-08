#!/bin/bash
# 2 つの版 A・B の nps を、4 つのコアで同時に (A 2 本・B 2 本) 走らせて比べる。回ごとに A と B のコアを入れ替える。
# この計算機はコアごと・時刻ごとの速さのぶれが ±15% ほどあるので、回数を重ねて比の平均と標準誤差を出す。
# usage: bench/speed/pair.sh ROUNDS A B [posfile] [depth]   (G2_PARAMS を渡せる。既定は ts_pct=0)
#   長い探索: G2_NODES=3000000 bench/speed/pair.sh 20 A B bench/speed/positions4.txt ""   (深さを空にするとノード数で止める)
R=$1; A=$2; B=$3; D=$(cd "$(dirname "$0")" && pwd); POS=${4:-$D/positions40.txt}; DEP=${5-8}
T=$(mktemp -d)
for r in $(seq $R); do
  if [ $((r % 2)) = 1 ]; then ca="0 2"; cb="1 3"; else ca="1 3"; cb="0 2"; fi
  for c in $ca; do ( G2_PARAMS=${G2_PARAMS:-ts_pct=0} taskset -c $c $A speed renju $DEP < $POS | grep total > $T/a${r}_$c ) & done
  for c in $cb; do ( G2_PARAMS=${G2_PARAMS:-ts_pct=0} taskset -c $c $B speed renju $DEP < $POS | grep total > $T/b${r}_$c ) & done
  wait
done
python3 - $T $R "$(basename $A)" "$(basename $B)" <<'PY'
import sys, re, glob, math, statistics
T, R, na, nb = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
def nps(f): return int(re.search(r'nps (\d+)', open(f).read()).group(1))
lr = []
for r in range(1, R + 1):
    a = [nps(f) for f in glob.glob(f'{T}/a{r}_*')]; b = [nps(f) for f in glob.glob(f'{T}/b{r}_*')]
    lr.append(math.log(sum(b) / sum(a)))
m = statistics.mean(lr); se = statistics.stdev(lr) / math.sqrt(len(lr)) if len(lr) > 1 else 0
print(f"{nb}/{na}: ratio {math.exp(m):.3f}  (95% {math.exp(m - 2 * se):.3f}..{math.exp(m + 2 * se):.3f}, rounds {len(lr)}, sd/round {statistics.stdev(lr) if len(lr) > 1 else 0:.3f})")
PY
rm -rf $T
