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
