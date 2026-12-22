# Rapfi NNUE 10 秒の負け方 (2026-12-22、THINKING_LOG 15.61)

- 対局: Rapfi NNUE 10 秒 x176 (cur1222_n10、G2 = claude/dev 4dc979b、15.59)。負け 164 局 (G2 黒 86)。
- 方法は 15.56 (docs/benchmarks/time_scaling_losses_mj/) と同じ。判定は古典 Rapfi (表あり) 30 万ノードだけで、NNUE の評価値・指し手は使っていない。
- `first_drops_nnue10.tsv`: `engine/tests/drops.py` (下がり 150 以上) の、負け局ごとの最初の悪手 (打つ前の評価が −300 より上)。列は 局面・G2 の手・Rapfi の手・下がり・前・後・`drops#対局 id#手数`。140 局分。
- `pz_nnue10.tsv`: そのうち G2 の手 ≠ Rapfi の手の 62 局面 (defense_test.py の問題集の形)。
- `resolve_at_*ms.txt`: その 62 局面を `engine/tests/defense_test.py -v` で G2 (4dc979b) に 3・10・30 秒で解かせた結果。2 列目が G2 の手、`NG(=bad)` は対局と同じ悪手。

- 注意 (15.62): 30 万ノードの判定は揺れが大きい。時間で直らない悪手 20 (違う局面 16) を 300 万・1000 万ノードで判定し直すと、揺れずに悪手と言えるものは 0 だった (`core_check/`)。
