# 新しい芯 cs (15.88) の検査側の記録: R-core の段の版・基準の表・段ごとの力 (2026-12-24〜25)

考えの流れと結論は [THINKING_LOG 16.142・16.143](../../THINKING_LOG.md)。ここは記録と数え直しの手順。
R-core = 診断用の Rapfi の切り替え `RAPFI_CORE=1` (engine/ には入らない。パッチは共有の場所 novel-search/core/)。段のビットは THINKING_LOG 16.142 (1)。

| 場所 | 中身 |
|---|---|
| `runs/p24_300k`・`p24_d8` | 24 局面 (`p24.txt`) を 30 万ノード・深さ 8 まで (R-core の段と sw1) |
| `runs/q151_1m`・`judge_new` | 16.141 の 172 局面を 100 万ノードで読んだ手と、足りない手の採点 (1000 万ノード、採点役 3 つ) |
| `runs/auc_100k`・`auc_300k` | 踏み込み 15 局面・良い手 20 局面 (`auc35.txt`、印は `auc35_lab.txt`) の手の後の値 |
| `runs/cs2_*`・`judge_cs2` | 同じ試験を cs b78880b で |
| `runs/fd3/` | cs b4dff19 (`fd_cs_<深さ>`) と pbrain-rapfi-core2 (`fd_rc_<深さ>`) を同じ深さで。まとめは `summary.txt` |
| `games/<新しい段><前の段>_<開局>` | 段の版どうしの 100 万ノードの対局 (R-core d60769ba、各 88 局) |
| `games/f33_f<旗>_<開局>` | 16.143 の旗 `ev_f33` の G2 対 sw1、100 万ノード |
| `games/f33_3s_c33`・`f33_3s_config.json`・`f33_3s_analysis.txt` | 16.143 の本番。既定 (c00) 対 `p_ev_f33=3` (c01)、3 秒、176 局ずつ (計画 `bench/confirm_16143.json`。集計は config.json と games.jsonl を同じ場所に置いて `bench/factorial.py analyze`) |

数え直し (リポジトリのルートで):
```bash
G=docs/benchmarks/coreref_2026-12-24/games
mkdir -p /tmp/g/a /tmp/g/b; gunzip -c $G/C3C2_nnbal44.jsonl.gz > /tmp/g/a/games.jsonl; gunzip -c $G/C3C2_b44.jsonl.gz > /tmp/g/b/games.jsonl
python3 bench/coreref/cran.py games C3:C2:/tmp/g/a,/tmp/g/b          # 段ごとの力
python3 bench/coreref/cran.py auc <auc の jsonl> docs/benchmarks/coreref_2026-12-24/runs/auc35_lab.txt
B=docs/benchmarks/sameeval2_2026-12-23
python3 bench/sameeval2/an2.py $B/n_m1.jsonl.gz,$B/n_m2.jsonl.gz,$B/c_b44_m1.jsonl.gz $G/f33_f1_nnbal44.jsonl.gz,$G/f33_f1_b44.jsonl.gz   # 旗のふるい
```
読ませる道具: `bench/coreref/cref.py` (R-core の段、環境 `RCORE`)、`csrun.py` (cs、環境 `G2BIN` が必要)。手の損は `bench/eqdepth/an.py`・`walkin.py`。
