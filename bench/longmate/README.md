# 相手の長い詰み (21〜41 手) に入る局面集 (THINKING_LOG 15.45、16.104 の wk1 を広げたもの)

審判 = Rapfi の探索 + G2 の評価式 (sw1)。`bench/rapfi_g2swap.patch` を当てた Rapfi を `RAPFI_SWAP=1` (評価の表だけ G2 の式) で、内蔵の設定のまま使う。
Engine の pre_delay は 0.15 秒 (Rapfi は手を返した直後の要求で読み始めずに止まることがある、16.104)。

1. `collect.py out.tsv run1 run2 ...`: /mnt/project-files/novel-search/runs/<run>/games.jsonl の G2 の負け局で、
   最初に審判の値を 300 点以上落とした G2 の手を探す (打つ前の値が −2000 未満なら打ち切り、審判の手と同じ手は飛ばす。16.104 の an1.py と同じ)。
   審判のノード数は `JUDGE_NODES` (今回 100 万。an1.py は 200 万)。出力: 打つ前の手順、G2 の手、審判の手、落ち、前の値、後の値、run#局#手数。
2. 後の値が相手の 21〜41 手の詰みの行を選び、`confirm.py` で 200 万ノードの審判で読み直して、21〜41 手の詰みのままの行を残す。
3. `check.py set.txt out.tsv`: 攻め側の手番の局面 (行: 手順<TAB>+Mnn<TAB>出所) で詰みを見つけるか (1/0)。
   g2_1m/g2_4m = G2 (g2-test timed、G2_NODES、根の詰め探索込み。持ち時間 3000 ms = 3 秒の対局と同じ)、
   g2rs_1m/g2rs_4m = 根の詰め探索なし (vct_pct=0,ts_pct=0、本体の探索だけ)、sw1_1m = 審判の Rapfi 100 万ノード。
   `G2TEST` に g2-test、`RAPFI_SW1` に Rapfi のあるディレクトリを渡す。
4. `abl.py set.txt out.tsv swap:abl ...` (15.46): Rapfi (`bench/rapfi_g2swap.patch` と `bench/rapfi_ablation.patch` を当てたローカルのビルド、`RAPFI_ABLDIR`)
   を `RAPFI_SWAP`・`RAPFI_ABL` の組ごとに 100 万ノードで読み、詰みを返したか。`ablsum.py out.tsv` で基準 (abl 0) との対の差 (増えた・減った局面) と ±√(増+減) を出す。
5. `sweep.py set.txt out.tsv "params" ...` (15.47): G2 の本体の探索だけ (vct_pct=0,ts_pct=0) を `NODES` (既定 400 万) で、G2_PARAMS (a=1,b=2 の書式、"" は既定) ごとに読み、詰みを見つけたか。
   `swsum.py out.tsv` で設定ごとの数と、既定との対の差 (増・減) と ±√(増+減)。
6. `mecheck.py in.tsv out.tsv` (15.48): 相手 (詰ませる側) の手番の局面を G2 の本体の探索だけで読み、手番側の詰みを見つけるか (1 / 詰まされる −1 / 0)。`TAGS=me,def`、`NODES=250000,1000000,4000000`。
   根が一本道 (block-five / only-move) なら、その手を打って続きを読む (check.py・sweep.py はこれをせず、一本道の局面を 0 と数えていた)。
   `sw1val.py in.tsv out.tsv` (env NODES) は審判 sw1 で手番側から見た値。`playout.py` は攻め = G2、受け = sw1 で指し進め、五ができるか。
7. `back.py in.tsv out.jsonl` (15.49): wk2 の行の棋譜を G2 の手番ごとにさかのぼり、「まだ負けていない」(sw1 200 万で詰まされない、かつ審判の手の後を ME 400 万で読んで相手の詰みがない) 最後の手番を探し、G2 の手と審判の手を形で分類する。
   G2 が審判と同じ手を打っていたら、さらにさかのぼる。`g2pick.py back.jsonl out.tsv` はその局面で G2 が 100 万・400 万・1600 万で選ぶ手。結果の局面集は `docs/benchmarks/longmate_2026-12-14/wk3/wk3.txt`。
