# 形ごとの成績を並べ方の外へ広げる (2026-12-27、THINKING_LOG 16.146)

土台は 15.92 の係数 c2ab + RP (16.145)。実行ファイルは枝 claude/core-cause-1798389574 (cb7ad88。後の 28ac420 も同じ木) から作ります。旗はどれも既定 0 です。

| 旗 | 案 | 結果 |
|---|---|---|
| cs_sn=16 | SN: 早い見切りの幅を、盤の脅威の組ごとに自分で動かす | 閉じた (悪化) |
| cs_rr=50・100 | RR: 削りを、形ごとの読み直しの割合で直す | 閉じた |
| cs_ws=50 | WS: 手数の上限を、手の成績で ±50% 動かす | 閉じた |
| cs_rq=3 | RQ: 直前の 2 手からの位置のずれ × 形の成績を、RP との差で足す | 対局で +3.2 点 (SE 2.3)。決まりに届かない |

| ファイル | 中身 |
|---|---|
| pos_new134.jsonl | 確かめ用の新しい 134 局面 (c2ab、c2ab + RP、RP の対局から bench/lostpairs.py の作り方で) |
| reads/r7.jsonl.gz | 削り・上限・見切り・根の 4 つを元の芯と入れ替えた 2^(4-1)。組の名の 1 = 決め直しの形 (元の係数を含む診断用の版。リポジトリに無い) |
| reads/r6cs.jsonl.gz | 元の芯 (cs6 = C4〜C6 の部品なし、csall = 全部) |
| reads/r8、r8q、r9.jsonl.gz | r8 = 1 巡目、r8q = RQ (どちらも 474 局面)、r9 = 新しい 134 局面 |
| games/rq_*.jsonl.gz | 250 万ノードの対局。対照は ../invorder_2026-12-27/games/c2r_* |

474 局面 = invorder の pos/r4_91 + coefloss の lost_pairs (84) + r2_188 + r3_111 をこの順につないだもの。読みは 100 万ノード。

```sh
A=docs/benchmarks/invorder_2026-12-27; G=docs/benchmarks/shapestat_2026-12-27/games
# RQ と c2ab + RP の差 (340 升): +0.032 SE 0.023
python3 $A/pairg.py $G/rq_nn.jsonl.gz $A/games/c2r_nn.jsonl.gz $G/rq_b44.jsonl.gz $A/games/c2r_b44.jsonl.gz $G/rq_d44.jsonl.gz $A/games/c2r_d44.jsonl.gz $G/rq_c44.jsonl.gz $A/games/c2r_c44.jsonl.gz
python3 $A/readpairs.py $G/../reads/r9.jsonl.gz $G/../pos_new134.jsonl 1000000 1 base= RQ3=
```
