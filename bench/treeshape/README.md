# 木の形の比較 (THINKING_LOG 16.131)

同じ評価式・同じノード数で、G2 と Rapfi (評価を G2 の式にしたもの、`RAPFI_SWAP=1`) の探索木の形を数え比べる道具。

- G2: `make rdump` の `build/g2-test-rdump` (`G2_RDUMP`)。1 回の探索の終わりに標準エラーへ `SH` (根からの実際の手数ごと)・`KM` (Knuth-Moore の種類 x 手数の帯)・
  `PS` (根の窓 1 回ごとの開始ノード数)・`EK` (alpha 以下 / beta 切りの節点の子の終わり方) を出す。数の意味は engine/src/rs.inc の `rs_sh` の注釈。既定のビルドには入らない。
- Rapfi: ローカルの診断用 Rapfi に `rapfi_shdump.patch` を当てたもの (`RAPFI_SHDUMP=1` で終了時に同じ形式で出す)。Rapfi のコードは engine/ に入れない。
- `shp.py g2|rapfi NODES OUT.jsonl [PARAMS|WRAPPER] [INPUT]`: 局面ごとに読ませて集める (4 並列)。入力は docs/benchmarks/treeshape_2026-12-22/sh_in.txt (600 局面)。
- `an.py A.jsonl B.jsonl ...`: 全部に結果がある局面だけで集計して並べる。`an2.py A B`: 手数ごと・根の色ごとの beta 切り / alpha 以下の率。

## 孤立した四の数え上げ (16.132)
- `lf.py N P [G2_PARAMS]`: `make rdump` の G2 で sh_in.txt の先頭 N 局面を P 並列で 100 万ノード読み、LF 行 (非 PV/PV × 孤立した四・ほかの四・三と受け・静かな手の
  読んだ数・子のノード・alpha を超えた数・子が葉) と LFO (一番外の孤立した四の下のノード) を集計する。BIN はファイルの先頭で指定。
- `lone_root.py RUN...`: 3 秒の対局 (`res/RUN/games.jsonl`) で G2 が打った手のうち孤立した四 (`pat4[me] == P4_BLOCK4` かつ `pat4[op] == 0`) を数える (`g2-test candfeat` を使う)。

## 削りと並べ方の否定の試験 (16.138)
- `make rdump` の G2 は、1 回の探索の終わりに `SV` (削った読みが alpha 以下で読み直しのなかった手の数と、元の深さで確かめた数・外れの数を文脈ごとに)、
  `SVN` (確かめに使ったノード)、`TR` (混ぜた順位 4 以降の beta 切りの手の、式だけ・表だけの順位)、`RE` (前の反復の all 節点で手間の一番大きかった手が、後の反復の決着の手か) も出す。
  確かめは環境変数 `G2_SV=K` のときだけ (K 手に 1 手、値は使わず数えるだけ。確かめのノードは本探索のノード数と上限から外す)。数の意味は engine/src/rs.inc の `rd_sv` の注釈。
- `rd16138.py BIN P [K]`: 16.131 の 486 局面 (docs/benchmarks/treeshape_2026-12-22/idx486.txt) を 100 万ノードで読み、集計と 16.138 で固定した判定を出す。
  K なしで TR・RE、K=4 で SV (確かめで本探索が変わるので分けて回す)。
  SV の確かめは、残り 6 手より深い節点では 1 手ごとに割合を半分にし (集計で重みを戻す)、1 回 300 万ノードまで (超えたら数えない)。3 並列で約 4 分。
  `RD_OUT=表.tsv` を付けると SV の文脈ごとの表 (重みなしの確かめ・重みつきの確かめ・外れ) を書き出す。16.138 の結果は docs/benchmarks/treeshape_2026-12-22/sv16138.tsv。
- `rd16139.py BIN P [生の記録.gz]` / `rd16139.py --from 生の記録.gz`: 16.139 案 GL・EV・FB の否定の試験。計測版 (`make rdump`) を `G2_SV=16` で 486 局面読み、
  確かめた手の記録 (RV)・節点の数え上げ (CE)・並べ方の点のばらつき (CS) から、16.139 で固定した基準の数を出す (2 並列で 4 分)。
  「効く外れ」(その節点がほかの手でも切れずに alpha 以下で終わった外れ) で数えるが、対局で効かなかった SV− の集まりも通るので、この数え方は前提の否定にだけ使う。
