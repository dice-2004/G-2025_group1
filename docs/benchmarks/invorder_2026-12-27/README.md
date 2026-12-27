# 手の並べ方と履歴の新しい作り (2026-12-27、THINKING_LOG 16.145)

決め直した芯 own (core-own f20e686) に、並べ方と履歴の案を旗で足して測った記録です。実行ファイルは枝 claude/core-cause-1798389574 から作ります (`p_cs=1` で own、旗はどれも既定 0)。

| 旗 | 案 | 結果 |
|---|---|---|
| **cs_rh=1,cs_rp=64** | **RP**: 2 番目以降で読んで切れた割合を、升 × その時の形の等級で数え、数が少ない間は升の成績に寄せる | 残った |
| cs_rh=1 | RH: 同じ割合を升だけで数える (相対履歴に近い) | これだけでは決まりに届かず |
| cs_rs、cs_rk | RS: 期待との差だけを数える、RK: 攻めと静かを分けて数える | 閉じた |
| cs_cf、cs_la、cs_df、cs_oc | 反証の筋・占めた升の値打ちを使う案 | 閉じた |

| フォルダ・ファイル | 中身 |
|---|---|
| pos/r2_188、r3_111、r4_91.jsonl | 負けが証明された手の後の局面 (巡ごとに新しく作った)。作り方は bench/lostpairs.py |
| pos/c44.txt、d44.txt | 足した対局の開局 (nnbal44・b44 と対称で重ならない 44 個と 38 個) |
| reads/r4、r4b、r5.jsonl.gz | 100 万ノードの読み。r4 = 新しい 91 局面で 10 版、r4b = 前の 383 局面 (coefloss の 84 + r2 + r3)、r5 = 474 局面 (r4 の 91 + 383) で 15.92 の係数 (C2) と RP を足した版 |
| reads/split_*.jsonl.gz | 落ちた部品の細分け。元の係数を含む診断用の版で読んだので、実行ファイルはリポジトリに無い |
| games/*.jsonl.gz | 250 万ノードの対局。own の側が測る版、相手は既定の G2。nnbal44 と b44 の対照は ../own_deep_2026-12-27/v_base_* と v_c2ab_*。c2r = 15.92 の係数 c2ab + RP |

```sh
D=docs/benchmarks/invorder_2026-12-27; G=$D/games; O=docs/benchmarks/own_deep_2026-12-27
# RP と own の差 (340 升): +0.091 SE 0.026
python3 $D/pairg.py $G/rp_nn.jsonl.gz $O/v_base_nn_2500000.jsonl.gz $G/rp_b44.jsonl.gz $O/v_base_b44_2500000.jsonl.gz $G/rp_c44.jsonl.gz $G/own_c44.jsonl.gz $G/rp_d44.jsonl.gz $G/own_d44.jsonl.gz
# c2ab + RP と c2ab の差 (340 升): +0.050 SE 0.023
python3 $D/pairg.py $G/c2r_nn.jsonl.gz $O/v_c2ab_nn_2500000.jsonl.gz $G/c2r_b44.jsonl.gz $O/v_c2ab_b44_2500000.jsonl.gz $G/c2r_c44.jsonl.gz $G/c2ab_c44.jsonl.gz $G/c2r_d44.jsonl.gz $G/c2ab_d44.jsonl.gz
python3 $D/readpairs.py $D/reads/r4.jsonl.gz $D/pos/r4_91.jsonl 1000000 1 own= RH= RP=     # 負けの証明の割合 (読み直さずに数える)
python3 $D/splitsum.py                                                                     # 細分け
```
