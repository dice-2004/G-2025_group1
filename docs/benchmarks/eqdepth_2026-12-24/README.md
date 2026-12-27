# 16.141 同じ深さで G2 と sw1 の読みの質を比べる (2026-12-24、診断)

考えの流れと結論は [THINKING_LOG 16.141](../../THINKING_LOG.md)。ここは記録と数え直しの手順。

## 結果の要点

- G2 の深さ 12 は sw1 (Rapfi の探索 + G2 の空点の値) の深さ 13.2 相当、G2 の 100 万ノードは sw1 の約 8.5 万ノード相当 (同じ質に約 12 倍のノード)。151 局面、採点役 3 つ。
- G2 の深さ 12 の木は、中の節点の数も実際の手数も sw1 の深さ 18 と同じなので、差は「質」(同じ木のどこに深さを配るか)。
- 木の中では、相手の長い勝ち筋の序盤の静かな攻めの手が 3〜21 番目に並び 1.75〜3.5 手削られる (または手数の枠で刈られる) 形で出る (`tr/w7trace.log`)。
- 手の後の値で踏み込みと良い手を見分ける力 (AUC) は sw1 0.84〜0.89、G2 はどの版も 0.52〜0.58。

## ファイル

| 場所 | 中身 |
|---|---|
| `pos.tsv.gz` | 440 局面 (16.137 の対照の対局 n_m1 + n_m2 + c_b44_m1 から 1 局 1 局面、`eqd.py positions --seed 141`) |
| `pos_use.tsv.gz` | 読ませた 172 局面 (相手の四を止めるだけの局面を除く) |
| `runs/r_g2`・`r_sw` | G2 深さ 6〜12、sw1 深さ 6〜20 (偶数) |
| `runs/r_g2n`・`r_swn` | 両方の 100 万ノード |
| `runs/r2_*` | 表 2: G2 `rs_lmr=0`・`rs_ext3=0,rs_tzx=0`・`ev_bl=1`、sw1 の RAPFI_ABL ビット 1 (葉の VCF)・2 (razoring)・32 (SE)・64 (null)・256 (相手の四の延長)・512 (LMR) を切った版、`swb` (葉の混ぜ合わせなし、RAPFI_BLW=256,0) |
| `runs/r3_g2oh` | 手で作った倍々の表の並べ方 (`rs_ord=2048,rs_rcm=0,rs_rfu=0`) の G2 100 万ノード |
| `runs/r3_g2bbl` | 組 B (15.84) + `ev_bl=1` の G2 100 万ノード |
| `judge/judge_m1`・`judge_m2` | G2 (置換表 256MB) と sw1 の 1000 万ノードの採点 (局面の番号の偶数・奇数、2 台目は対局のスレッドの台) |
| `judge/judge_rc`・`judge_rc_m2` | 元の古典 Rapfi (内蔵の設定) の 1000 万ノードの採点 (偶数・奇数) |
| `sh/align*.gz` | 木の形 (手数ごとの節点数)。G2 は G2_RDUMP の SH (列 0 = 入った節点、列 1 = 葉)、Rapfi は RAPFI_SHDUMP (c0 = 残り > 0 で入った節点、c1 = 残り ≤ 0 の葉。葉の VCF の節点は数えない)。`align4` は葉の VCF を切った sw1 |
| `tr/` | 手で追った 19 局面 (`mate.txt`・`rest.txt`・`more*.txt`)、踏み込みの 15 局面の試験 W1〜W7 の台本と記録、`w7_traces.tgz` (G2 の読み筋の追跡の生の出力) |
| `out/t_3j.txt`・`w_3j.txt` | 表 1・表 2 と踏み込みの率 (採点役 3 つ)。`t_2j`・`w_2j` は G2 と sw1 の採点役だけ |

`tr/` の台本は作業用の場所 (`/home/user/diag/eqd`) を前提に書いた使い捨て。数え直しには下の手順を使う。

## 数え直し

```
cd <作業用の場所>   # 上のファイルを gunzip して置く
E=<repo>/bench/eqdepth
BASE="r_g2.jsonl r_sw.jsonl r_g2n.jsonl r_swn.jsonl"
R=$(ls r2_*.jsonl r3_*.jsonl)
C="judge_m1.jsonl judge_m2.jsonl judge_rc.jsonl judge_rc_m2.jsonl"
python3 $E/an.py --pos pos.tsv --cache $C --base $BASE --runs $R --judges g2,sw:0,rc --boot 400 --align align.json align2.jsonl align4.jsonl
python3 $E/walkin.py --pos pos.tsv --cache $C --base $BASE --runs $R --judges g2,sw:0,rc
```

## 使ったプログラム

- G2: `g2-test` md5 8088e0a1 (表 1・表 2 の G2 と `r3_g2oh`)、`ev_bl` のある版 232fe388 (`ev_bl=1` と `r3_g2bbl`。既定の読みは同じ)。追跡は `make trace` の `g2-test-trace` (claude/dev bc2c557 から、既定の読みは同じ)。どれも根の詰み探索なし (`vct_pct=0,ts_pct=0`)、置換表 64MB。
- sw1: 診断用 Rapfi (`/mnt/project-files/novel-search/sameeval2/rapfi-abl-7bd6.patch`、md5 7bd636ae、`RAPFI_SWAP=1`)。G2 の空点の値に Rapfi の評価の表への最小二乗の倍率 (黒 0.0862・白 0.0912) を掛けて使う。
- 葉の混ぜ合わせを替える版: 実行のスレッドの pbrain-rapfi-blw (c18f868f)。
- 古典 Rapfi: 内蔵の設定の pbrain-rapfi (6676c70b)。

## 物差しの限り

実行のスレッドの 15.87 で、この採点 (3 つの採点役の損の中央) は、対局の結果が分かっている 14 設定で順位相関 0.29 と、数 % の差の案の順位を予測しなかった。G2 と sw1 (約 200 Elo) や 3 倍以上のノードの違いのような大きな差の診断にだけ使う。
