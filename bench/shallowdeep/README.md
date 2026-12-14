# 浅い読みと深い読みで手が変わる局面の分析 (THINKING_LOG 15.43)

- `one.sh N idx`: pos.txt の idx 行を G2 で N ノード読む (1 局面 1 プロセス。同じプロセスで続けて読むと置換表・履歴が残って結果が変わる)。
  `MS` で時間の上限 (根の詰み探索の持ち時間がこれで決まる)。中の g2t-sd は `make` の build/g2-test。
- `an.py cand.tsv out.jsonl` (行: idx 手順 浅い手S 深い手D、`NS`/`ND`/`MS`/`J`): 1 局面ずつ
  反復ごとの最善手と値、S と D を打った後を深く読んだ値と読み筋、追跡ビルド (`make trace` → build/g2-test-trace、an.py の TR) で
  「S/D + 深い読み筋」に沿った節点の扱いを出す。浅い読みの反駁が深い読みと違うときは、その反駁の後の深い読み筋も追う。
  受けが一つしかない局面 (block-five、only-move) は打ち進めてから読む。
- 追跡の印 (G2_TRPATH): N 節点に入った、M 筋の手を読む (i 並び順、r 削り 1/4 手単位、hm HN の順位、f/t/df 四・三・ふさぐ)、
  R 読み直し、V 値、P 手数の枝刈りで外れた、U 筋の手まで回らずに節点を出た、X 節点ごと返った (leaf/tt/fut)、Z 節点の最善。
- `agg.py out.jsonl rap_sd.txt`: 筋で最初に「全部の深さで読まれなかった」所の種類を数える。`fl.py`: fail low/high、並び順、部品を抜いた時の手。
- `rapmv.py N in out`: 表あり古典 Rapfi で N ノード読んだ手と評価 (行の局面の手番側から)。
