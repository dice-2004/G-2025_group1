# 決め直した芯 c2r と前の係数の cs の差の内訳 (2026-12-28、THINKING_LOG 15.94)

診断用の実行ファイルは元の係数を含むので、リポジトリには入れていません。相手はどれも今の既定、250 万ノードです。

| ファイル | 中身 |
|---|---|
| games.jsonl.gz、config.json | 2^(5−1) の要因計画 1,408 局 (dev160 の升 0〜87)。levels が +1 なら決め直しの側 |
| effects.py、effects.txt | 主効果・組の効き・ほかを全部どちらかの側にしたときの効き (Elo) と、組ごとの得点 |
| cs_nb、c2r_nb | 3 秒の対局と同じ 44 開局 × 色の 88 局ずつ |
| csoff_nn、csoff_b44、csfull_b44 | 部品を抜いた cs と、cs そのもの (nnbal44・b44) |
| result9.md | 9 回目の候補 (15.95)。値を知らない担当が書いた |

`python3 docs/benchmarks/coregap_2026-12-28/effects.py docs/benchmarks/coregap_2026-12-28 400` で数え直せます (リポジトリの直下で)。
