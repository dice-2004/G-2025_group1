# 3 秒→10 秒で負け方がどう変わるか (2026-12-12、THINKING_LOG 15.31)

- 対局: docs/benchmarks/2026-12-12_current.md の古典 Rapfi 10 秒 x176 (cur1212_r10) と 3 秒 x176 2 本 (cur1212_r3・cmp_cur_r3)。G2 は e8a3e62。
- `first_drops_*.tsv`: `engine/tests/drops.py` (Rapfi 30 万ノード、下がり 150 以上) の、負け局ごとの最初の悪手 (打つ前の評価が −300 より上のもの)。列は drops.py と同じ (手順・G2 の手・Rapfi の手・下がり・前・後・対局)。
- `resolve_*`: その局面を `engine/tests/defense_test.py -v` で G2 (e8a3e62) に 3 秒・10 秒・30 秒で解かせた結果。読むのは G2 の手 (2 列目) が bad (= 対局の手) か good (= Rapfi の手) か別の手か。
  ok/NG の判定 (相手に詰みが出るか) は形勢の悪手には甘すぎるので使わない。
- G2 の手 = Rapfi の手の行 (10 秒 40/69、3 秒 80/137) は、Rapfi 30 万ノードの評価が手の前後で揺れただけ (地平線) なので数えない。
