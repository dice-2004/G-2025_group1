# G2 — 新エンジン

授業版 (`gomoku_ai.c` + `logics/`) に代わる新しい五目並べエンジン。計画は [docs/ROADMAP.md](../docs/ROADMAP.md)。

## ビルドと実行

```bash
make -C engine          # engine/build/pbrain-g2 (Gomocup エンジン), engine/build/g2-test
make -C engine test     # 差分更新の自己検証 + Python レフェリーとの禁じ手照合
make -C engine check    # PR の自動検査と同じもの (test + 既定の探索の木 + 決まり)。ci/README.md
make g2class            # リポジトリ直下: 授業の枠組みに G2 を組み込んだ ./gomoku_g2
python3 bench/match.py g2 legacy --rule renju    # 対局 (bench/README.md)
```

## 構成

| ファイル | 内容 |
|---|---|
| `src/types.h` | 盤の定数 (最大 20 路、番兵 5 マス)、座標変換、ルール構造体 |
| `src/rule.c` | Gomocup のルール番号 (0/1/4) と授業審判の `check` (1..7) から `Rule` を作る |
| `src/pattern.c/.h` | 線パターン表。中心 ±5 マスの並び (20 ビット) → 五/達四/四/活三/… を色別に表引き。ルールが変わったら作り直す (約 0.12 秒) |
| `src/board.c/.h` | 盤面。着手/戻しで周囲 40 マスのキーとパターンを差分更新。Zobrist ハッシュ。連珠の禁じ手判定 (偽の三三を再帰で除外) |
| `src/vcf.c/.h` | VCF (四の連続) / VCT (四と活三の連続) 詰み探索。連珠の禁じ手を両側で考慮。置換表つき。API は `vcf_solve` / `vct_solve` / `tss_solve` (パス時の相手の詰み) / `vcf_defenses` (相手の VCF の受け) / `vct_defenses` (相手の VCF・VCT の受け) |
| `src/tz.c/.h` | 脅威圏: 手番側がパスしたら相手に VCF があるか (`tz_probe`)、あればその手順を崩し得る点 (圏、平均 4 点) を返す。手順はハッシュで覚え、直近の手順を別の局面で再生して使い回す。VCT の受けの省略 (`g_and_zone`) と、探索の調整値 `p_tz` / `p_nmp` / `p_own_vcf` (既定無効) で使う。健全性は `g2-test tzcheck <rule>` |
| `src/dfpn.c/.h` | 証明数探索 (df-pn) の VCT `dfpn_vct`。受けの候補は脅威圏 (達四の点ごとの勝ち手順の圏の共通部分、またはパスしたときの VCF の圏) と受け側の四。ルートで上限時間の `p_vct_pct` % (既定 20) まで使う (`p_vct_dfpn=1`、既定)。`g2-tss dfpn <rule> [nodes]` |
| `src/l3.c/.h` | λ3 の証明数探索 `l3_win` (試作、既定では使わない)。脅威 = 打って相手がパスしたら VCT がある手 (静かな手を含む)。受けの候補は VCT の証明の圏 (`dfpn_vct_zone`) と受け側の三・四。`p_dfver_l3=1` で選んだ手の確かめに使う。`g2-tss l3 / l3opp <rule> [nodes] [ms]`、`g2-tss l3count`、`g2-tss zonecheck` |
| `src/fvcf.c/.h` | VCF 専用の軽い盤 `fvcf_solve` / `fvcf_replay`: 盤は読むだけで、触ったマスの並びと攻め側のパターン・四の点の集合だけを差分で持つ。`tss_solve(TSS_VCF)` と tz.c の手順の再生と結果・ノード数まで一致 (`g2-tss fvcfcheck <rule> [nodes] < 手順` / `fvcfrand <rule> [games] [seed]` で照合)。`p_fvcf=1` で脅威圏・ルートと末端の VCF に使う |
| `src/tp.c/.h` | 脅威の潜在力 (試作、既定では使わない): 「打ってパスしたら VCF」の点の数を両方の色で数える。根から `p_tp` 手目の局面の値の補正、`p_tpo` で手の並べ方、`p_tpv` で VCF の旗を葉 (1) か残り深さ 1 (2) の値に足す。`g2-tss potential <rule> [nodes] [lo]` |
| `src/rz.c/.h` | 反証の圏 (試作、既定では使わない): 相手に反証された読み筋から遠い静かな手を本探索で読まない / 縮める (`p_rz`、`p_rz_rad` など) |
| `src/ts.c/.h` | 評価で手を並べる αβ の脅威探索 `ts_win` (反復深化)。攻めは四・三・「打った後にパスしたら VCF」の手 (三でない脅威)、受けは脅威圏と自分の四。ルートで df-pn の後に自分の勝ちを上限時間の `p_ts_pct` % (既定 20) まで探す。選んだ手の確かめ (`p_dfver_ts`)、本探索の中 (`p_ts_tree`) にも使える (既定では使わない)。`g2-tss ts / tsopp <rule> [depth] [ms]` |
| `src/eval.c/.h` | 評価の表: 4 方向のパターンの組 (12^4) → 点数。盤面の評価は空点の点数の和 (Board.vsum を差分更新) の手番側 − 相手側。重みは `tests/tune_eval.py` で調整 |
| `src/search.c/.h` | 本探索の入口と、前の芯 rs (`INFO p_cs 0` で使う): 反復深化 + PVS + aspiration、置換表、強制手、killer/history、LMR、ルートで VCF/VCT と相手 VCF への受け。調整用の値は `INFO p_<名前> <値>` (`search_set_param`) |
| `src/cs.inc` | **既定の探索の芯 cs** (`p_cs` = 1、2026-12-28 から。連珠と標準の規則で使い、自由の規則では前の芯 rs)。反復深化 + αβ、葉は四の連続の読みと、読みの間に数えた評価の補正 (`p_cs_ec`)。根の詰み探索は呼ばない。骨組みは `docs/CORE_SPEC.md`、値と由来は `docs/CORE_COEF.md`。1 スレッドだけで読むので、`INFO thread_num` は効かない。複数スレッドで動かすなら `INFO p_cs 0` を付ける |
| `src/book.c/.h` | 開局ブックの表引き `book_probe` (15 路、黒白とも 6 手目まで)。8 対称を正規化したキーで `book_data.c` を二分探索。連珠 (禁じ手ありのルール) と自由 (standard も共用) の 2 表。空点でない手・黒の禁じ手・五/達四の点がある局面では使わない。`INFO book 0` で無効、`INFO book 2` で相手の活三への受けにも使う |
| `src/book_data.c` | 開局ブックのデータ (自動生成: `book/build_book.py`) |
| `book/gen_book.py` | 開局ブックの生成: Rapfi (古典評価・1 局面 10〜30 秒) で、G2 の手番は最善手、相手の手番は multi-PV 上位の手とサイト AI の実戦の手を全部たどる。解析は `book/analysis_<rule>.jsonl` に貯める (途中再開可) |
| `book/build_book.py` / `book/check_book.py` / `tests/book_test.c` | `book_<rule>.txt` → `src/book_data.c`、C の表引きと Python の正規化の照合 (`make test` に含む) |
| `src/think.c/.h` | 持ち時間 (timeout_turn / time_left) から 1 手の上限と目安を決めて本探索を呼ぶ |
| `src/gomocup.c` | Gomocup プロトコル (START/RESTART/INFO/BEGIN/TURN/BOARD/TAKEBACK/ABOUT/END) |
| `src/class_entry.c` | 授業の `calcPutPos` 入口 |
| `ci/` | PR の自動検査 (`g2-check`): 期待する探索の木、埋め込みの表の一覧、決まりの検査。説明は `ci/README.md` |
| `tests/g2_test.c` | `selftest` (差分更新 = 作り直し の検証)、`forbid` (禁じ手の一覧出力)、`bench` (着手速度)、`speed` (固定深さの探索速度、`tests/speed_positions.txt`)、`features` (評価調整用の特徴量) |
| `tests/tune_eval.py` | 評価の重みを棋譜の勝敗に合わせる (Texel 法)。`python3 engine/tests/tune_eval.py bench/results/*/games.jsonl` |
| `tests/analyze.py` | 棋譜の局面をエンジンに考えさせて探索ログを見る |
| `tests/compare_forbidden.py` | 禁じ手判定を `bench/rules.py` と照合 |
| `tests/tss_test.c` | `g2-tss`: VCF/VCT を局面列に対して解く (`solve`/`opp`/`defend`/`vctdefend`)、問題集 (`puzzles`) |
| `tests/puzzles/tactics.txt` | 詰み問題集 (手作りの禁じ手問題 + 実戦から収集した 95 問)。`make test` で解く |
| `tests/tss_verify.py` | VCF の勝ち手順を別実装のレフェリー (`bench/rules.py`) で検証 |
| `tests/vcf_brute.py` | 遅いが単純な VCF 全探索 (C 版との照合用) |
| `tests/check_defenses.py` | `vcf_defenses` / `vct_defenses` (`--vct`) が相手の詰みを消す手を全部返すかを総当たりで確認 |
| `tests/rapfi_label.py` / `tss_compare.py` | Rapfi の詰み評価を正解ラベルにして VCT の再現率・矛盾を数える |
| `tests/tss_bench.sh` | VCF/VCT の速度と再現率 (連珠の終盤 1507 局面 `puzzles/renju_endgames.*`、正解は Rapfi の詰み評価) |

## パターンの定義

マス p に色 c を置いたとき、1 方向の線について (p を含む五だけを数える):

- `F5` 五 (ルールにより「ちょうど五」か「五以上」)
- `OL` 長連 (黒の長連が禁じ手のとき)
- `F4` 達四: 五にする点が 2 つ、5 マス離れている (`_XXXX_`)
- `D4` 一直線の四四: 五にする点が 2 つ以上だが達四ではない (`X.XXX.X` の中央など)
- `B4` 四: 五にする点が 1 つ
- `F3`/`B3` 活三/止め三: 次の 1 手で `F4`/`B4` にできる (連珠の黒は `D4`・`OL` になる手を除く)
- `F2`/`B2`/`F1`/`B1` 同様に 1 段ずつ

4 方向を合わせた `Pattern4` は FIVE > FLEX4 (達四・四四) > BLOCK4_FLEX3 (四三) > … の順。

## 検証状況 (2026-10-22)

- 差分更新: ランダム 300 局 x 着手/戻しで作り直しと完全一致 (連珠・自由・標準)
- 禁じ手: ランダム 2000 局面・約 39 万点で Python 版と不一致 0
- 速度: 着手+戻し 約 158 万回/秒、探索 約 83 万ノード/秒 (2026-10-22、方向ごとの差分更新後)
