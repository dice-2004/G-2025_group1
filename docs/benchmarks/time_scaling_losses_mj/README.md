# 今の既定 (MJ) の 10 秒の負け方 (2026-12-22、THINKING_LOG 15.56)

- 対局: 古典 Rapfi 10 秒 x176 (cur1221m_r10、G2 = claude/dev f45cf12、既定 MJ)。15.31 (docs/benchmarks/time_scaling_losses/) と同じ方法。
- `first_drops_10s_mj.tsv`: `engine/tests/drops.py` (Rapfi 30 万ノード、下がり 150 以上) の、負け局ごとの最初の悪手 (打つ前の評価が −300 より上)。7 列目は `対局名#対局 id#手数`。
- `pz_all.tsv`: そのうち G2 の手 ≠ Rapfi の手の 17 局面 (defense_test.py の問題集の形)。
- `resolve_at_*ms.txt`: その 17 局面を `engine/tests/defense_test.py -v` で G2 (f45cf12) に 3・10・30 秒で解かせた結果 (行の順は pz_all.tsv と違い、152 局分 15 行のあとに残り 2 行)。読むのは 2 列目の G2 の手が bad (対局の手) か good (Rapfi の手) か。

- 注意 (15.62 で追記): 判定は古典 Rapfi 30 万ノード。core 6 を 300 万・1000 万ノードで判定し直すと、揺れずに悪手と言えるのは 1 だけだった (docs/benchmarks/nnue10_losses_2026-12-22/core_check/)。数は判定の揺れを多く含む。
