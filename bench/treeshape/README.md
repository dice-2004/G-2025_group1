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
