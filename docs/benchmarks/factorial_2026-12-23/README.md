# 要因計画 16.135 の対局 (2026-12-22〜23)

THINKING_LOG 16.135。既定で無効のフラグ 6 個 (NB・IE・MB・IP・IO・LD) の 2^(6−1) 要因計画 (32 組 × 88 升 = 2816 局、3 秒、相手 `rapfi-n1m`、連珠、開局 `bench/openings/renju_nnbal44.txt`)。
バイナリは claude/dev dee2417 (= 2a70f37 の engine/)、既定の木 143819。

- `games_16135.jsonl.gz`: 2816 局 (2 台分を job 番号でまとめたもの)。各行に `cfg` (組の番号)・`levels` (因子の水準)・`cell`・`rank`・`g2` (G2 の色) が入る。
- `config.json`: 計画・組の一覧・開局 (1 台目の実行時のもの。`args.cells` は 1 台目の範囲)。
- `analysis_16135.txt`: `python3 bench/factorial.py analyze` の出力 (主効果・交互作用・色別・選ぶ規則)。

集計し直すには:
```bash
mkdir -p /tmp/f16135 && cp config.json /tmp/f16135/ && gunzip -c games_16135.jsonl.gz > /tmp/f16135/games.jsonl
python3 bench/factorial.py analyze /tmp/f16135
```

## 確かめの対局 (2026-12-23、THINKING_LOG 16.135 の「確かめの結果」)

今の既定 (c00) 対 既定 + IE + IP (c01、`p_rs_root=100` + `p_rs_aw=60`)、同じバイナリ、88 升 × 4 回 = 352 局ずつ (計画 `bench/confirm_16135.json`、seed 2135)。
結果 212.5 対 201 (−3.3%、z −1.04) で不採用。黒番 +9.1%・白番 −15.6%。

- `confirm_games_16135.jsonl.gz`: 704 局 (2 台分を job 番号でまとめたもの)。
- `confirm_config_16135.json`: 1 台目の実行時の設定 (`args.cells` は 1 台目の範囲 0-43)。
- `confirm_analysis_16135.txt`: `python3 bench/factorial.py analyze` の出力。

```bash
mkdir -p /tmp/c16135 && cp confirm_config_16135.json /tmp/c16135/config.json && gunzip -c confirm_games_16135.jsonl.gz > /tmp/c16135/games.jsonl
python3 bench/factorial.py analyze /tmp/c16135
```

## IE を黒番だけで (2026-12-23、THINKING_LOG 16.136)

G2 が黒番の升だけ (44 升 × 16 回)、今の既定 (c00) 対 既定 + `p_rs_root=100` (c01)、同じバイナリ、704 局ずつ (計画 `bench/confirm_16136.json` を reps 16 に延ばしたもの、seed 2136)。
結果 393.5 対 412 (+2.6%、z 1.22) で不採用。

- `ieblack_games_16136.jsonl.gz`: 1408 局 (2 台分を job 番号でまとめたもの)。
- `ieblack_config_16136.json`: 1 台目の延長の実行時の設定 (reps 16、`args.cells` は 1 台目の範囲 0-21)。
- `ieblack_analysis_16136.txt`: `python3 bench/factorial.py analyze` の出力。

```bash
mkdir -p /tmp/b16136 && cp ieblack_config_16136.json /tmp/b16136/config.json && gunzip -c ieblack_games_16136.jsonl.gz > /tmp/b16136/games.jsonl
python3 bench/factorial.py analyze /tmp/b16136
```
