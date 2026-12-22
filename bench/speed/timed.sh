#!/bin/bash
# 1 手の時間を決めた探索 (対戦と同じ) で、2 つの版の nps と深さを比べる。4 つのコアに A 2 本・B 2 本を同時に走らせ、回ごとにコアを入れ替える。
# usage: bench/speed/timed.sh ROUNDS A B OUTDIR [ms]   (既定 3000 ms。G2_PARAMS を渡せる。何も渡さなければ対戦と同じ既定の設定)
# 1 回 = 16 局面 × ms。出力は回ごとの比の平均と 95% の幅、平均の深さ
R=$1; A=$2; B=$3; O=$4; MS=${5:-3000}; D=$(cd "$(dirname "$0")" && pwd); SP=$D/../../engine/tests/speed_positions.txt
mkdir -p $O
for r in $(seq $R); do
  if [ $((r % 2)) = 1 ]; then ca="0 2"; cb="1 3"; else ca="1 3"; cb="0 2"; fi
  for c in $ca; do ( taskset -c $c $A timed renju $MS < $SP > $O/A_r${r}_c$c.txt ) & done
  for c in $cb; do ( taskset -c $c $B timed renju $MS < $SP > $O/B_r${r}_c$c.txt ) & done
  wait
done
python3 - $O $R "$(basename $A)" "$(basename $B)" <<'PY'
import sys, glob, math, statistics
O, R, na_, nb_ = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
def rd(f):   # 1 行 = 手 点 深さ ノード ms 理由
    n = ms = 0; dep = []
    for l in open(f):
        p = l.split()
        if len(p) >= 5: n += int(p[3]); ms += int(p[4]); dep.append(int(p[2]))
    return n, ms, dep
lr, da, db, na, nb = [], [], [], [], []
for r in range(1, R + 1):
    A = [rd(f) for f in glob.glob(f'{O}/A_r{r}_*')]; B = [rd(f) for f in glob.glob(f'{O}/B_r{r}_*')]
    a = sum(x[0] for x in A) / sum(x[1] for x in A); b = sum(x[0] for x in B) / sum(x[1] for x in B)
    lr.append(math.log(b / a)); na.append(a); nb.append(b)
    for x in A: da += x[2]
    for x in B: db += x[2]
m = statistics.mean(lr); se = statistics.stdev(lr) / math.sqrt(len(lr)) if len(lr) > 1 else 0
print(f"{nb_}/{na_}: nps {statistics.mean(na)*1000:.0f} -> {statistics.mean(nb)*1000:.0f}, ratio {math.exp(m):.3f} (95% {math.exp(m-2*se):.3f}..{math.exp(m+2*se):.3f}, rounds {R}), depth {statistics.mean(da):.2f} -> {statistics.mean(db):.2f}")
PY
