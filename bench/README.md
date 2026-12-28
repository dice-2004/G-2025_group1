# bench/ — 対局ハーネス・強さ測定ツール

エンジン同士を自動で対局させ、勝率と Elo 差を出すためのツール群です。
エンジンは **Gomocup (piskvork) プロトコル** で話すことを前提にしています。
授業の枠組み (`calcPutPos`) の AI は `pbrain_adapter.c` で包んで Gomocup エンジンにします。

## 準備

```bash
make bench                # bench/build/pbrain-legacy (授業版AIの Gomocup 版) をビルド
bench/setup_rapfi.sh      # 基準エンジン Rapfi を ../rapfi-src に取得し ../rapfi-bin にビルド
```

Rapfi の置き場所は環境変数 `RAPFI_DIR` で変えられます (既定は `<repo>/../rapfi-bin`)。

## ツール

| ファイル | 役割 |
|---|---|
| `match.py` | 2 エンジンの対局 (先後入替・並列)。勝敗、Elo 差と 95% 信頼区間、LOS、終局理由、思考時間を出す |
| `ladder.py` | 複数エンジンの総当たり/隣接対戦から Elo 表を推定 |
| `gen_openings.py` | Rapfi の評価で互角に近い開局を集める (`openings/*.txt`) |
| `show.py` | `games.jsonl` の棋譜を盤面表示 |
| `rules.py` | レフェリー: `freestyle` / `standard` / `renju` / `class` (授業審判そのもの) |
| `engine.py` | Gomocup エンジンのサブプロセスラッパー |
| `pbrain_adapter.c` | `calcPutPos` 形式の AI を Gomocup エンジンにするアダプタ |
| `bots/simple_bot.py` | 参照用の弱いボット (random / greedy) |
| `engines.json` | エンジン名とコマンドの登録表 (このマシンだけの登録は `engines.local.json`、git 管理外) |
| `tree_stat.py` | 木の形の比べ。局面集を G2 (`make -C engine tstat` の `pbrain-g2-tstat`) と表なし Rapfi (`rapfi_tstat.patch`) に読ませ、手数ごとの節点の種類・読んだ手の数・cut・手の種類ごとのノードを集計 (`run` / `report`) |
| `oracle_eval.py` | 局面と手の組を Rapfi 古典の固定ノードで読み、手の値を付ける (長い VCT は見落とすので詰みの判定は G2 の読みと組にする) |
| `hybrid.py` | 手数で 2 つのエンジンを切り替える Gomocup エンジン (どの段階で差が出るかの測定用) |
| `spsa.py` | 評価の重み (`spsa_eval.json` の 35 個) を相手との対局の勝ち負けで合わせる SPSA。状態は `--state` の JSON に書き、続きから回せる。合わせる持ち時間と判断する持ち時間をそろえること (THINKING_LOG 11.11) |
| `puzzles/timeres10_renju.tsv` | 時間で直らない悪手 29 局面 (古典 Rapfi 10 秒の負け局の最初の悪手。core 12 = G2 が 10・30 秒でも繰り返す、eval/search = 表なし Rapfi も繰り返すか)。`engine/tests/defense_test.py --puzzles ... -v` で、悪手を繰り返す数を見る (THINKING_LOG 15.32) |
| `puzzles/errors_marked_renju.tsv` | 古典 Rapfi 戦の最初の悪手 57 局面に、元の Rapfi 10 秒と G2 10 秒の値で印 (eval / search/root / search/four_first / search/other / label_noise / already_lost) を付けたもの (THINKING_LOG 15.34) |
| `rapfi_g2swap.patch` / `rapfi_ablation.patch` / `rapfi_tstat.patch` | 測定用のローカルの Rapfi の改造 (表なし Rapfi・部品の切り分け・木の形の集計)。engine/ には入れない |
| `speed/verify.sh` | 同じ木の確かめ。`g2-test speed` の 5 組の局面 (連珠 16・別の 40・自由 16・標準 16・ノード数上限 300 万で 4 局面) の出力から時間を消して書き出す。2 つの版の出力が diff で一致すれば同じ木 |
| `speed/ir.sh` | 探索の命令数 (valgrind callgrind、6 局面・深さ 8・ルートの詰み探索なし、起動の分を引く)。時間は ±5〜20% ぶれるので、小さな差はこれで比べる |
| `speed/wall.sh` | 実時間の nps。版を交互に何回か、1 つのコアに固定して走らせ、最大と中央を出す (対戦を止めた静かな計算機で) |
| `speed/pair.sh` | 実時間の nps の比 (2026-12-08 から主に使う)。4 つのコアに版 A を 2 本・B を 2 本同時に走らせ、回ごとにコアを入れ替えて、比の平均と 95% の幅を出す。対戦と同じく 4 本が記憶を取り合う状態で測れる (1 本だけで測ると置換表の待ちが見えない。THINKING_LOG 17.10)。同じ版どうしで 0.99 (±3%、20 回)。長い探索は `G2_NODES=3000000 bench/speed/pair.sh 20 A B bench/speed/positions4.txt ""`。`G2_PARAMS` は両方に渡る (既定 `ts_pct=0`)。MJ 既定 (2026-12-21〜) では 40 局面・深さ 8 の木が小さい (226 万ノード) ので、短い探索は深さ 10 (`bench/speed/pair.sh 30 A B bench/speed/positions40.txt 10`、906 万ノード) で測る |
| `speed/timed.sh` | 対戦と同じ 1 手の時間 (既定 3 秒) で nps と深さを比べる (2026-12-22)。16 局面を A 2 本・B 2 本同時、回ごとにコアを入れ替える。`bench/speed/timed.sh 4 A B /tmp/out` (1 回 約 50 秒) |

## 使い方

```bash
# 現行AI vs 1手読みボット、連珠ルール、1手1秒、互角開局 20 個 x 先後 = 40 局、4 並列
python3 bench/match.py legacy greedy --rule renju --tc 1000 --openings bench/openings/renju_balanced.txt -j 4

# 授業審判 (check=7) で対局。黒の「授業審判だけが反則と判定する手」も負けになる
python3 bench/match.py legacy greedy --rule class --check 7

# ラダー (Elo 表)
python3 bench/ladder.py random legacy greedy rapfi-d2 rapfi-n1k rapfi-n10k --pairs adjacent --rule renju \
    --openings bench/openings/renju_balanced.txt

# 棋譜を見る
python3 bench/show.py bench/results/<dir>/games.jsonl 3 5
```

`--openings` は開局ファイルか数字 (その数のランダム開局) を受け付けます。
結果は `bench/results/<日時>_<A>_vs_<B>/` (git 管理外) に出ます。残したい結果は
`docs/benchmarks/` に要約を書いてください。

## 強さの物差し (2026-12-02 時点)

案の採否は、同じ日の既定を対照として並べて回し、次の 3 つを合わせて判定する (300ms と 1 秒で良し悪しの符号が逆になる案があったため)。
開局は 2026-12-06 から `openings/renju_nnbal44.txt` (44 開局、2 回並べて 176 局) を先後入れ替えで打つ。以前は互角 22 開局 `openings/renju_swing22.txt` (下の表の局数はこちらで 22 開局を何回並べたか × 2)。

| 物差し | G2 の持ち時間 | 相手 | 局数 | 所要 (4 コア) | 1σ |
|---|---|---|---|---|---|
| 短 | 300ms | `rapfi-n100k` | 176 (4 回並べる) | 約 10〜20 分 | 約 6.5 勝 |
| 中 | 1 秒 | `rapfi-n300k` | 88 (2 回並べる) | 約 8 分 | 約 4.5 勝 |
| 長 | 3 秒 | `rapfi-n1m` | 176 (4 回並べる) | 約 40 分 | 約 5 勝 |

```bash
python3 bench/match.py "cmd:engine/build/pbrain-g2+p_x=1@名前" rapfi-n300k --rule renju --tc 1000 --openings <22 開局を 2 回並べたファイル> -j 4 --resume
```

長考のときだけ効く案 (例: `p_long_ms`) もあるので、目標のサイト (1 手 3〜5 秒) に近い「長」を最後の判定に使う。

### 同じノード数の物差し (浅い・深い、2026-12-08)

時間の代わりにノード数で止めると対局が決まった結果になり、同時に何本も回せる。開局は `gen_openings.py --count 141 --seed 77 --nodes 100000` の 141 開局 × 先後 = 282 局。
G2 は `+p_vct_pct=0+p_ts_pct=0+max_node=N` (根の解き手は時間で動くので切る)、`--tc 20000`。

| 物差し | G2 のノード数 | 相手 | 局数 | 所要 (4 コア、1 本だけ) |
|---|---|---|---|---|
| 浅い (3 組) | 組 a 8/10/12 万、b 9/11/13 万、c 8.5/10.5/12.5 万 | `rapfi-n100k` | 各 282 | 1 本 約 8 分 |
| 深い | 33/40/47/54 万 | `rapfi-n300k` | 各 282 | 1 本 約 17 分 |

浅い物差しは削りを増やす案に不利に出ることがある。三・四の手も削る `p_rs_tact=0` は浅い 3 組では −27/846 だったが、深い 4 本では +53/1128 (THINKING_LOG 16.46)。
探索の形を変える案は深い物差しでも測る。どちらも、同じ日の既定を対照として並べて回す。

### 要因計画でまとめて測る (2026-12-22、`factorial.py`、THINKING_LOG 16.135)

1 つずつの A/B (3 秒 352 対 352) の差の標準誤差は約 3.1% (352 局あたり 11 局、2σ ≈ 44 Elo) で、小さな得は見えない。
既定 off のフラグを何個かまとめて測るときは、2 水準の (一部実施) 要因計画にする。すべての対局がすべてのフラグの比較に使われ、
各組が各「升」(開局 × G2 の色) を同じ回数打つので開局と色の偏りは消える。2816 局なら各フラグの標準誤差は約 1.5%。

```bash
# 計画ファイル (因子と on のときの引数、一部実施の生成関係) は bench/factorial_16135.json が例
python3 bench/factorial.py run --plan bench/factorial_16135.json --engine cmd:<pbrain-g2 の写し> --opp rapfi-n1m \
    --rule renju --tc 3000 --openings bench/openings/renju_nnbal44.txt -j 4 --out <出力> --resume [--cells 0-43]
python3 bench/factorial.py analyze <出力> [<別のマシンの出力> ...]
```

- 打つ順は、升の順をシードで並べ替え、升ごとに全組を続けて打つ (1 升 = 1 ブロック)。`--cells` は升の順位の範囲で、複数のマシンで分担するときに使う
  (1 つのブロックは 1 台で打つので台の速さの差は比較に入らない)。途中で止めても、そろったブロックだけで集計する。
- analyze は、ブロックごとの差 (on の平均 − off の平均) の平均とばらつきから主効果・2 因子交互作用・色別の効果・G2 の 1 手の時間を出し、
  16.135 で決めた選ぶ規則と途中の打ち切りの規則の判定を表示する。選んだ組は、選ぶのに使っていない新しい対局で同じバイナリの対照と並べて確かめる。
- バイナリは対局中に変わらないよう写して使う (build/ は編集で変わる)。
- 2 組だけの計画 (1 因子) にすれば、同じバイナリの対照と並べた A/B の確かめになる (例 `bench/confirm_16135.json`)。
  計画に `"g2": "black"` (または `"white"`) を足すと、G2 がその色の升だけを打つ (片方の色でだけ働くフラグの確かめ。例 `bench/confirm_16136.json`)。
- **学び (16.135)**: 主効果は「ほかの因子の水準で平均した効果」で、既定にするのは「ほかがすべて off の角での効果」。角での効果は選ばなかった因子との
  交互作用を足すので、誤差はふつうの A/B 並みに大きい。要因計画はふるいに使い、採否は角での新しい対局で決める (16.135 では IE + IP が確かめで −3.3%)。
- 片方の色だけの確かめ (16.136) の差の標準誤差は、352 局ずつで約 3.1%、704 局ずつで約 2.2%。+2% 前後の差を 2σ で見るには 1 色あたり約 2000 局ずつ要る。

## 互角開局セット (2026-12-06 から正本)

`openings/renju_swing22.txt` は黒に偏っていた (G2 vs NNUE 3 秒で、結果が開局と色でほぼ決まる。THINKING_LOG 15.13)。
そこで、採否と「勝ち越し」判定の開局を `openings/renju_nnbal44.txt` (44 開局、両色で 88 局) に替える。swing22 は過去の結果との比較用に残す。

作り方:

```bash
python3 bench/gen_openings.py --rule renju --engine rapfi-nnue --nodes 300000 --verify-nodes 1000000 \
    --threshold 60 --count 48 --jobs 4 --seed 1000 --out <出力>
```

- ランダムな 3〜5 石の開局 (`match.random_openings`、中心から半径 3) を作り、Rapfi NNUE に評価させる
- 黒視点の評価の絶対値が 60 以下を、30 万ノードと 100 万ノードの両方で満たすものだけ残す (約 3500 候補から 2% 程度)
- 盤の 8 通りの対称で同じになる開局は 1 つにまとめる (`sym_key`)
- 2026-12-06 は seed 1000 / 50000 / 90000 の 3 回分を合わせ、重複を除いた先頭 44 個を使った

NNUE の使い道は「どの開局で測るか」を選ぶことだけ。開局の評価値や NNUE の指し手は、エンジン・開局ブック・学習のどれにも入れない。

## 開発用と最終確認用の開局集 (2026-12-27、THINKING_LOG 16.147)

nnbal44 などの古い開局は、案選びに何度も使ったので、そこでだけ良い案を選びやすい。新しい案は次の 2 つで測る。

| ファイル | 開局 | 使い道 |
|---|---|---|
| `openings/renju_dev160.txt` | 160 (両色で 320 局) | 案の選別。何度使ってもよい |
| `openings/renju_final100.txt` | 100 (両色で 200 局) | **採用の判断のときだけ**。選別・調整・原因調べに使わない。使ったら下の表に書く |

作り方:

```bash
python3 bench/gen_openings.py --rule renju --engine rapfi-nnue --pre-nodes 30000 --pre-threshold 150 \
    --nodes 300000 --verify-nodes 1000000 --threshold 60 --count 260 --jobs 4 --seed 300000 \
    --exclude <これまでの開局ファイル全部> --out <出力>
```

- 残す決まりは nnbal44 と同じ (黒視点の評価が 30 万と 100 万ノードの両方で ±60 以内)。先の 3 万ノードは、大きく片寄った候補を早く捨てるためだけ
- `--exclude` で、これまでの開局 (renju_nnbal44・renju_swing22・renju_balanced・b44・c44・d44・nb44x2 と、c44・d44 の元の 141 個) と、盤の 8 通りの対称も含めて同じものを除いた
- 分け方: 見つかった順に 0 から番号を付け、13 で割った余りが 0〜7 なら開発用、8〜12 なら最終確認用
- NNUE の評価は開局を選ぶことだけに使う。評価値はファイルに残していない。エンジン・開局ブック・学習には入れない

最終確認用を使った記録:

| 日付 | 案 | 結果 |
|---|---|---|
| 2026-12-28 | c2ab + RP + RQ + 手数の上限 4 + d (16.147)。今の既定と 3 秒 200 局、rapfi-n1m と 3 秒 200 局ずつ | 今の既定と 125/200 = 62.5% (SE 3.1)。rapfi-n1m と 122.5/200、同じ開局の今の既定 117.5/200。合わせた z 3.24 で、採用 (PR 159) |
| 2026-12-28 | 評価の補正 EC (16.147)。今の既定 (上の行の版) と 3 秒 200 局、rapfi-n1m と 3 秒 200 局 | 今の既定と 116.5/200 = 58.3% (SE 3.3)。rapfi-n1m と 146/200 = 73.0%、上の行の版は 122.5/200。合わせた z 3.72 で、採用 (PR 161) |

## 完成条件の測り方 (2026-12-02 決定)

- 勝ち越しの判定: 互角の開局集 `openings/renju_nnbal44.txt` (2026-12-06 から。それ以前は `renju_swing22.txt`) を黒白入れ替えて両方打ち、Rapfi NNUE 相手に黒番・白番それぞれ 50% 超
- 開局ルールのないサイト AI 戦の白番は記録する (`docs/benchmarks/web/RESULTS.md`) が、完成条件には含めない
  (開局の制約がない連珠・自由は黒有利で、白番の勝ち越しは原理的に届かない可能性が高いため)

## ルール

| `--rule` | 内容 | Gomocup `INFO rule` |
|---|---|---|
| `freestyle` | 五連以上で勝ち | 0 |
| `standard` | ちょうど五連で勝ち (長連は勝ちでない) | 1 |
| `renju` | 黒の長連・四四・三三は禁じ手で負け (三三は「禁じ手でない手で達四にできる三」を再帰判定) | 4 |
| `class` | 授業の審判 `.libgomoku.c` の `gameEndProcess` を共有ライブラリにして直接呼ぶ。`--check` で禁じ手の種類 | 4 を送る |

`class` の審判は本物の連珠と判定が違います (例: `XX.XXXX` のように五にならない並びを四四と判定する)。
授業の大会向けの検証は必ず `class` で行ってください。

## 新しいエンジンを足すには

- Gomocup プロトコルを話す実行ファイルを作り、`engines.json` に `{"cmd": ..., "cwd": ..., "info": {...}}` を追加する
- `calcPutPos` 形式なら `pbrain_adapter.c` とリンクすればよい (Makefile の `bench` ターゲット参照)
- `info` は開始時に `INFO key value` として送られる (Rapfi なら `max_node`, `max_depth` で強さを絞れる)
- 手を返した直後に次のコマンドを受けると取りこぼすエンジン (Rapfi) は `pre_delay` (秒) を付ける

## 注意

- 時間切れは `tc × --time-factor + --time-margin` 秒を超えたら負け
- `pbrain-legacy` は対局ごとに一時ディレクトリで動くので、学習による
  `opening_book.csv` / `learning_data.dat` の書き換えはリポジトリに影響しない (`LEARNING_MODE=PRODUCTION`)

## Rapfi NNUE を相手にする
- `git clone --depth 1 https://github.com/dhbloo/rapfi-networks` し、`mix9svq/*`・`classical/*`・`config-example/config.toml` を `pbrain-rapfi` と同じディレクトリに置く (起動時に `Evaluator set to mix9svq` と出る)。
- `bench/engines.local.json` (git に入れない) に `rapfi-nnue` (持ち時間) や `rapfi-nnue-n50k` (`max_node`) として登録する。NNUE の評価・手は対戦相手としてだけ使う (学習のラベル・開局ブックに使わない)。
- 登録には `"pre_delay": 0.05` を必ず付ける (engines.json の `rapfi` と同じ)。付けないと、手を返した直後に送った TURN を Rapfi が取りこぼし、`-j 4` では 88 局中 40〜55 局が Rapfi の時間切れになった (2026-12-04。`-j 1` では起きにくい)。

### 負けの証明の割合で候補を絞る (2026-12-27、`proofrate.py`、THINKING_LOG 16.144)

負けが確かな手の後の 84 局面を 30 万ノードで読み、相手の勝ちを証明できた割合を版ごとに比べます。芯の部分ごとの損の順を対局の前に当てました (相関 0.99、5 つの段)。Elo の大きさは出ないので、決めるのは 250 万ノードか 3 秒の対局です。

```sh
python3 bench/proofrate.py 既定= 候補=rs_tact=1        # 最初の版が対照。-n ノード数、-j 並列数、--bin g2-test
python3 bench/factorial_elo.py <factorial.py の出力>   # 要因計画の部分ごとの Elo と SE
```
