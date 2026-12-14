# 長い詰みに入る局面集 wk2 (2026-12-14、THINKING_LOG 15.45)

- `wk2.txt` (128 局面): 手順 (G2 が詰みに入った直後、攻め側の手番)<TAB>+Mnn (審判 200 万ノードの詰みの手数)<TAB>出所 (run#局#手数)<TAB>打つ前の値<TAB>審判の手。
  出所: 10 秒の負け 72 (cur1212_r10 = 古典 Rapfi 10 秒、ib10 = rapfi-n1m 相手の 10 秒、ma10_ctl)、3 秒の負け 56 (mb_ctl_r1/r2 = rapfi-n1m、cmp_cur_r3 = 古典 Rapfi)。
  どれも既定 (rs_tact0 + HN + IB) の G2。
- `wk2_check.tsv`: 詰みを見つけたか (bench/longmate/check.py)。`wk1_check.tsv`: 16.104 の wk1 19 局面を同じ道具で。
- `drops.tsv`: 走査した 344 局の「最初に 300 点以上落とした手」263 行 (審判 100 万ノード)。`cand2m.txt`: 21〜41 手の詰み 130 行を 200 万ノードで読み直した値 (最後の列)。
