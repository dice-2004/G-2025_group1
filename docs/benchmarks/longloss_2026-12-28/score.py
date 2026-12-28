#!/usr/bin/env python3
"""直接の対局の得点を、開局ごとにまとめた誤差で出す。

使い方: score.py 名前=自分の名前 ...   例: score.py len1000000=c2r sw_wd=own h_mc6=own
games/名前_dev*.jsonl.gz と 名前_fin*.jsonl.gz を合わせて数える。両方の色がそろった開局だけを使う。
"""
import glob, gzip, json, math, os, sys

here = os.path.dirname(os.path.abspath(__file__))
for arg in sys.argv[1:]:
    name, me = arg.split("=")
    by_open = {}
    for path in sorted(glob.glob(f"{here}/games/{name}_dev*.jsonl.gz") + glob.glob(f"{here}/games/{name}_fin*.jsonl.gz")):
        for line in gzip.open(path, "rt"):
            g = json.loads(line)
            color = "black" if g["black"] == me else "white"
            pt = 0.5 if g["winner"] in (None, "draw") else float(g["winner"] == color)
            by_open.setdefault(str(g["opening"]), []).append(pt)
    v = [sum(x) / 2 for x in by_open.values() if len(x) == 2]
    if len(v) < 2:
        print(f"{name}: 対局が足りない")
        continue
    m = sum(v) / len(v)
    se = math.sqrt(sum((x - m) ** 2 for x in v) / len(v) / (len(v) - 1))
    p = min(0.999, max(0.001, m))
    print(f"{name:12} {len(v) * 2:4} 局 {m:.3f} SE {se:.3f} Elo {-400 * math.log10(1 / p - 1):+.0f}")
