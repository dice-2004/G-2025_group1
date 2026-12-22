# 静かな局面の 2 手比べ問題集 (THINKING_LOG 15.64)

- pairs.py: 15.63 の 30 局 (NNUE 10 秒) の互角の局面 508 (古典 Rapfi 1000 万で ±800 の内、打たれた手が 300 万・1000 万の最善手と違う) で、打たれた手と 1000 万の最善手の後を古典 Rapfi 300 万・1000 万で評価 → pairs.tsv (値は手番側から)。
- set.tsv: 2 つの判定が同じ向きに 50 点以上差をつけた 172 組。列 = 番号、局面、良い手、悪い手。
- pf_out.tsv: `g2-test pairfeat renju` の出力 (508 行、打たれた手 / 最善手の順に static xq2 xq4 cover_me cover_op temp)。
- one.sh / run.sh: G2 を固定ノードで 1 局面 1 プロセスで読ませ、良い手 (1)・悪い手 (-1)・他 (0) を数える。`./run.sh TAG "G2_PARAMS" NODES`。res_*.tsv が結果。
- NNUE の評価値・指し手は使っていない (NNUE の手は打たれた手として出るだけで、良し悪しは古典 Rapfi が決める)。
