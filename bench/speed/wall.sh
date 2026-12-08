#!/bin/bash
# 実時間の nps: 版を交互に ROUNDS 回ずつ、1 つのコアに固定して走らせる (対戦を止めた静かな計算機で)。
# 最後に版・局面集ごとの最大と中央の nps を出す。
# usage: bench/speed/wall.sh ROUNDS OUT BIN...   (CORE=2 で固定するコアを変える)
R=$1; OUT=$2; shift 2; C=${CORE:-2}
D=$(cd "$(dirname "$0")" && pwd); SP=$D/../../engine/tests/speed_positions.txt
: > $OUT
for r in $(seq $R); do
  for b in "$@"; do
    n=$(basename $b)
    echo "r$r $n speed16: $(taskset -c $C $b speed renju 8 < $SP | grep total)" >> $OUT
    echo "r$r $n speed16_ts0: $(G2_PARAMS=ts_pct=0 taskset -c $C $b speed renju 8 < $SP | grep total)" >> $OUT
    echo "r$r $n pos40_ts0: $(G2_PARAMS=ts_pct=0 taskset -c $C $b speed renju 8 < $D/positions40.txt | grep total)" >> $OUT
  done
done
python3 - $OUT <<'PY'
import sys, re, collections, statistics
d = collections.defaultdict(list)
for l in open(sys.argv[1]):
    m = re.match(r'r\d+ (\S+) (\S+): .*nps (\d+)', l)
    if m: d[(m.group(2), m.group(1))].append(int(m.group(3)))
for k in sorted(d):
    v = d[k]
    print(f"{k[0]:12s} {k[1]:20s} max {max(v):>8} med {int(statistics.median(v)):>8} n {len(v)}")
PY
