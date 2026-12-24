# 16.138 案 SV (抜き取りの確かめで LMR を較正する) の対局の記録 (2026-12-23〜24)

THINKING_LOG 16.138「案 SV の作りと測り方」「案 SV の結果」の対局。判定の基準は対局の前に固定した (commit 9847864)。

- G2: 案 SV を足したバイナリ (md5 3883f58984c7…、ブランチ claude/design-svcal-1798064521 の 9847864。旗なしは claude/dev の既定と同じ木 143819)。
  写しは /mnt/project-files/novel-search/sameeval2/bin/pbrain-g2-sv-3883f589。
- 条件: 100 万ノード `+max_node=1000000+p_vct_pct=2+p_ts_pct=2+p_rs_svk=32+p_rs_svm=M`、相手は sw1-n1m (診断用 Rapfi + G2 の評価式、100 万ノード。
  16.137 と同じ。`../sameeval2_2026-12-23/README.md`)、`--rule renju --tc 30000 --opening-moves 3`、1 台目で同時に 2 局ずつ。
- 開局: `../sameeval2_2026-12-23/nnbal44.txt` と `b44.txt` (各 44)。開局 × G2 の先後 = 88 升ずつ。100 万ノードの対局は同じ升なら同じ手順になるので 1 升 1 局。
- 対照: G2 既定の同じ升 `../sameeval2_2026-12-23/n_m1.jsonl.gz` (nnbal44) と `c_b44_m1.jsonl.gz` (b44)、S0 31.2%。
  新しいバイナリの旗なしで 4 局を打ち直し、対照と同じ手順になることを確かめた。

| ファイル (`.jsonl.gz`) | 版 | `rs_svm` | 升 |
|---|---|---|---|
| `svpm_nn_m1`・`svpm_b44_m1` | SV± (削りを増やす向きも減らす向きも使う) | 3 | nnbal44・b44 |
| `svmi_nn_m1`・`svmi_b44_m1` | SV− (減らす向きだけ) | 2 | nnbal44・b44 |
| `sv0_b44_m1` | 確かめだけ (削りは動かさない、参考) | 0 | b44 |

集計 (`analysis.txt`、リポジトリの直下で実行):

```
C=docs/benchmarks/sameeval2_2026-12-23; D=docs/benchmarks/svcal_2026-12-24
python3 bench/sameeval2/an2.py $C/n_m1.jsonl.gz,$C/c_b44_m1.jsonl.gz \
  $D/svpm_nn_m1.jsonl.gz,$D/svpm_b44_m1.jsonl.gz $D/svpm_nn_m1.jsonl.gz $D/svpm_b44_m1.jsonl.gz \
  $D/svmi_nn_m1.jsonl.gz,$D/svmi_b44_m1.jsonl.gz $D/svmi_nn_m1.jsonl.gz $D/svmi_b44_m1.jsonl.gz $D/sv0_b44_m1.jsonl.gz
```

| 版 | 176 升 | d (SE) | nnbal44 | b44 |
|---|---|---|---|---|
| 対照 | 31.2% | — | 23.9% | 38.6% |
| SV± | 33.0% | +1.7% (3.5%) | +4.0% (5.7%) | −0.6% (4.1%) |
| SV− | 29.3% | −2.0% (3.3%) | −6.2% (5.2%) | +2.3% (4.0%) |
| 確かめだけ | — | — | — | +2.3% (4.6%) |

判定: SV± は「大きな効果なし」、SV− は閉じる。3 秒 ×352 には進まない。G2 の 1 手の時間 (`bench/sameeval2/an1.py`): 対照 0.524 / 0.458 秒 (nn / b44)、
SV± 0.465 / 0.358 秒、SV− 0.456 / 0.392 秒、確かめだけ — / 0.364 秒 (別の時刻・別の負荷なので比べない)。
