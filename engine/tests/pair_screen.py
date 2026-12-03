#!/usr/bin/env python3
# 使い方: PAIRS=engine/tests/puzzles/pairs_big_renju.tsv python3 engine/tests/pair_screen.py 255 "G2_PARAMS の形の設定"
"""手の比べの問題集で、G2 の変種が 2 つの子 (G2 の手 / Rapfi の手) を Rapfi と同じ順に並べるかを数える。
usage: pairscreen.py <ms> [G2_PARAMS] ; -j 4 で並列"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
T = os.environ.get("PAIRS", "/home/user/G-2025_group1/engine/tests/puzzles/pairs_rapfi_renju.tsv")
G2T = "/home/user/G-2025_group1/engine/build/g2-test"
ms = int(sys.argv[1]); params = sys.argv[2] if len(sys.argv) > 2 else ""
rows = []
for l in open(T):
    if l.startswith("#") or not l.strip(): continue
    m, a, b, ea, eb = l.rstrip("\n").split("\t")
    rows.append((m, a, b, int(ea), int(eb)))
lines = []
for m, a, b, ea, eb in rows:
    lines += [m + " " + a, m + " " + b]
env = dict(os.environ, G2_PARAMS=params)
chunks = [lines[i::4] for i in range(4)]
def run(c):
    return subprocess.run([G2T, "timed", "4", str(ms)], input="\n".join(c) + "\n", capture_output=True, text=True, env=env).stdout.split("\n")
outs = list(ThreadPoolExecutor(4).map(run, chunks))
val = {}
for c, o in zip(chunks, outs):
    for l, r in zip(c, o):
        val[l] = -int(r.split()[1])   # 打った側から
def clamp(v): return max(-20000, min(20000, v))
res = {"all": [0, 0], "nonmate100": [0, 0]}
for m, a, b, ea, eb in rows:
    va, vb = val[m + " " + a], val[m + " " + b]
    if ea == eb: continue
    ok = (vb > va) == (eb > ea) if va != vb else 0.5
    res["all"][0] += ok; res["all"][1] += 1
    if abs(ea) < 20000 and abs(eb) < 20000 and abs(ea - eb) >= 100:
        res["nonmate100"][0] += ok; res["nonmate100"][1] += 1
print(ms, " ".join("%s %.1f/%d (%.1f%%)" % (k, v[0], v[1], 100 * v[0] / v[1]) for k, v in res.items()))
