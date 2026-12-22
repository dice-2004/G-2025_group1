# 木の形の比較 (THINKING_LOG 16.131)

同じ評価式・同じノード数で、G2 と Rapfi (評価を G2 の式にしたもの、`RAPFI_SWAP=1`) の探索木の形を数え比べる道具。

- G2: `make rdump` の `build/g2-test-rdump` (`G2_RDUMP`)。1 回の探索の終わりに標準エラーへ `SH` (根からの実際の手数ごと)・`KM` (Knuth-Moore の種類 x 手数の帯)・
  `PS` (根の窓 1 回ごとの開始ノード数)・`EK` (alpha 以下 / beta 切りの節点の子の終わり方) を出す。数の意味は engine/src/rs.inc の `rs_sh` の注釈。既定のビルドには入らない。
- Rapfi: ローカルの診断用 Rapfi に `rapfi_shdump.patch` を当てたもの (`RAPFI_SHDUMP=1` で終了時に同じ形式で出す)。Rapfi のコードは engine/ に入れない。
- `shp.py g2|rapfi NODES OUT.jsonl [PARAMS|WRAPPER] [INPUT]`: 局面ごとに読ませて集める (4 並列)。入力は docs/benchmarks/treeshape_2026-12-22/sh_in.txt (600 局面)。
- `an.py A.jsonl B.jsonl ...`: 全部に結果がある局面だけで集計して並べる。`an2.py A B`: 手数ごと・根の色ごとの beta 切り / alpha 以下の率。
