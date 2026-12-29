# 新しい開発用の開局 dev160 での測り直しと、手の損の場所 (2026-12-28、THINKING_LOG 16.147)

開局は bench/openings/renju_dev160.txt。dev1〜dev4 は、上から 40 行ずつ分けたものです。両方の色で打ちます。
土台は 15.92 の係数 c2ab + RP (旗 cs_rh=1, cs_rp=64)。RQ は cs_rq=3。実行ファイルは枝 claude/core-cause-1798389574 から作ります。

| 名前 (games/名前_devN) | 対局 | 数える側の名前 |
|---|---|---|
| c2r、rq | c2ab + RP、c2ab + RP + RQ 対 今の既定。250 万ノード | — (下の pairg.py で数える) |
| t3 | c2ab + RP + RQ 対 今の既定。1 手 3 秒、同時 3 局 | own |
| t3l4 | c2ab + RP + RQ + 手数の上限 4 + d (cs_mc_a=40, cs_mc_b=10) 対 今の既定。1 手 3 秒、同時 3 局 | own |
| fin_fin1、fin_fin2、fin_fin2b | 最終確認。t3l4 と同じ版 対 今の既定、最終確認用の 100 開局、3 秒 (fin2 は 25 開局ずつ 2 台で分けた) | own |
| n1m_l4_fin1・2、n1m_ctl_fin1・2 | 最終確認。同じ版 (l4) と今の既定 (ctl) が、それぞれ rapfi-n1m と、同じ 100 開局、3 秒 | l4、ctl |
| rule_freestyle、rule_standard | 自由・標準の規則で、新しい芯 100 万ノード 対 前の芯 rs 140 万ノード (速さの差をそろえた数。前の芯の根の詰み探索は 0.6 秒ずつまで) | own |
| t3ec | 案 EC (cs_ec=7) 対 今の既定 (PR 159 の版)。1 手 3 秒 (dev4 は 20 開局ずつ 2 台で分けた) | own |
| ecfin_own_fin1・2 | EC の最終確認。今の既定 (PR 159 の版) と、最終確認用の 100 開局、3 秒 | ec |
| ecfin_n1m_fin1・2 | EC の最終確認。rapfi-n1m と、同じ 100 開局、3 秒。比べる相手は n1m_l4 | ec |
| ecfin_std | EC 対 今の既定、標準の規則、100 万ノード | ec |
| mt4 | 新しい芯の 1 スレッド (EC なし) 対 前の芯 rs の 4 スレッド、3 秒、1 局ずつ | cs1 |
| sm4 | 今の既定 (PR 161) の 4 スレッド 対 1 スレッド、3 秒、1 局ずつ (競合を直す前の版) | own |
| sm4b | 競合を直した版の 4 スレッド 対 1 スレッド。14 局で止めた (分け方を替えたため) | own |
| sd_old | 案 SD (PR 171) の 4 スレッド 対 前の版 (PR 165) の 4 スレッド、3 秒、1 局ずつ | own |
| sd_one | 案 SD (PR 171) の 4 スレッド 対 1 スレッド、3 秒、1 局ずつ | own |
| tf1m | 案 TF。100 万ノードの上限まで次の反復を始める版 対 上限の 60% を過ぎたら始めない版 (3 秒の `soft_pct=60` と同じ形)。試し用のビルドだけにある旗 `p_cs_softn` | own |
| ek_ed、ek_eke、ek_ekh | 今の既定 (PR 161) に、案 ED (`cs_ecx=7`)、案 EK の補正の表だけ (`cs_keep=25`)、並べ方の成績だけ (`cs_keeph=25`) を足した版 対 今の既定。100 万ノード。旗は試し用のビルドにだけある | own |
| fsec | 自由の規則。新しい芯 + EC (PR 165 の版、`p_cs=2`、100 万ノード) 対 前の芯 (`p_cs=0`、140 万ノード) | own |
| ec_a7 | 案 EC の 3 つの組を使う版 (cs_ec=7) 対 使わない版。どちらも c2ab + RP + RQ + 4 + d、100 万ノード | own |
| sw_rw、sw_rs1、sw_rs4、sw_rw3 | 根のうち、窓、上抜けの読み直し、止め方、窓 + 読み直しだけを元の形に戻した版 対 c2ab + RP | own |
| len1000000、len2500000 | c2ab + RP 対 元の芯。100 万・250 万ノード | own |
| pt1000000 | c2ab + RP に外した部品 5 つを入れ直した版 対 c2ab + RP | own |
| sw_wd、sw_ct、sw_lm | c2ab + RP の 1 段だけを元の形に戻した版 対 c2ab + RP。wd = 手数の上限、ct = 早い見切り、lm = 削りの式 | own |
| sw_ev、sw_rt、sw_lf、sw_e5 | 同じく、評価の単位、根、葉の差、延長を 1 つずつ | own |
| h_wb4 | 4 + d の上の案 WB (cs_wb=20) 対 4 + d。どちらも c2ab + RP + RQ | own |
| sw_rs | 評価の単位・根・葉の差・延長の 4 つをまとめて元の形に戻した版 対 c2ab + RP | own |
| h_ld30 | 案 LD (cs_ld=30) 対 c2ab + RP + RQ | own |
| h_mc6 | 上限を 6 + 1.5d に狭めた版 対 c2ab + RP + RQ。向きを知った後に選んだ値なので、比べる目印だけに使う。既定の候補ではない | own |

元の芯と元の形を含む診断用の実行ファイルは、リポジトリにありません (Rapfi に近い係数を含むため)。
reads/ は証明の割合の読みで、lb1 = 案 RW・RD・RB、rc1 = 案 RC、len250k と len4m = 読む長さを変えたもの、av1m = 「同じ負けの手をまた選ぶ割合」(使えなかった物差し)。

```sh
D=docs/benchmarks/longloss_2026-12-28
python3 $D/score.py t3ec=own sm4=own sm4b=own sd_old=own sd_one=own tf1m=own ek_ed=own ek_eke=own ek_ekh=own fsec=own ecfin_own=ec ecfin_n1m=ec ecfin_std=ec mt4=cs1 rule_freestyle=own rule_standard=own fin=own n1m_l4=l4 n1m_ctl=ctl ec_a7=own t3l4=own sw_rt=own sw_rw=own sw_rs1=own sw_rs4=own sw_rw3=own t3=own h_wb4=own sw_rs=own len1000000=own len2500000=own pt1000000=own sw_wd=own sw_ct=own sw_lm=own h_mc6=own h_ld30=own
# 1 手の平均時間 (手数・平均・最大)。開局の手数の偶奇を見て、手番を合わせる
python3 $D/tstat.py $D/games/sd_one_dev2.jsonl.gz
A=docs/benchmarks/invorder_2026-12-27; G=$D/games
# RQ と c2ab + RP の差: +0.048 SE 0.033
python3 $A/pairg.py $(for i in 1 2 3 4; do echo $G/rq_dev$i.jsonl.gz $G/c2r_dev$i.jsonl.gz; done)
```
