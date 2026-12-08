#!/usr/bin/env python3
"""長い勝ち (攻め側の手番で、相手がどう受けても N 手で五になる局面) を、G2 が何ミリ秒で見つけるかを測る。

  python3 bench/longwin.py [--set engine/tests/mates_renju.txt] [--min 19 --max 31] [--ms 10000]
                           [--bin engine/build/g2-test] [--params "rs_x=1,..."] [-j 4] [--out res.tsv]

局面集の書式: 手順<TAB>+M<手数><TAB>出典 (engine/tests/mates_renju.txt と同じ。# で始まる行は読まない)。
G2_VERBOSE の反復ごとの行で、点が 29000 を超えた最初の時刻を「見つけた時刻」とする
(最後の行の点が詰みなら、その ms も候補)。見つからなければ ms の 2 倍を罰として置く (PAR2)。
指標: 1 秒・3 秒・ms 以内に見つけた数と、log2(時刻) の平均 (小さいほど速い)。
"""
import argparse, math, os, re, subprocess, sys
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument("--set", default=os.path.join(HERE, "..", "engine", "tests", "longwin_renju.txt"))
ap.add_argument("--min", type=int, default=19)
ap.add_argument("--max", type=int, default=31)
ap.add_argument("--ms", type=int, default=10000)
ap.add_argument("--bin", default=os.path.join(HERE, "..", "engine", "build", "g2-test"))
ap.add_argument("--params", default="")
ap.add_argument("--rule", default="renju")
ap.add_argument("-j", type=int, default=4)
ap.add_argument("--out", default="")
ap.add_argument("--nodes", type=int, default=0, help="ノード数で止める (時間は ms のまま上限)。見つけた「時刻」の代わりにノード数 (千単位) を数える")
a = ap.parse_args()

pos = []
for line in open(a.set):
    if line.startswith("#") or not line.strip():
        continue
    f = line.rstrip("\n").split("\t")
    m = re.match(r"\+M(\d+)", f[1]) if len(f) > 1 else None
    if not m:
        continue
    k = int(m.group(1))
    if a.min <= k <= a.max:
        pos.append((f[0], k, f[2] if len(f) > 2 else ""))

VL = re.compile(r"^depth\s+(\d+).*?score\s+(-?\d+)\s+nodes\s+(\d+).*?time\s+(\d+)")


def run(p):
    moves, k, src = p
    env = dict(os.environ, G2_VERBOSE="1")
    if a.params:
        env["G2_PARAMS"] = a.params
    if a.nodes:
        env["G2_NODES"] = str(a.nodes)
    r = subprocess.run([a.bin, "timed", a.rule, str(a.ms), "1"], input=moves + "\n", capture_output=True, text=True, env=env)
    found = None
    depth = None
    for line in (r.stderr + "\n" + r.stdout).splitlines():
        mm = VL.match(line)
        if mm and int(mm.group(2)) > 29000 and found is None:
            found, depth = (int(mm.group(3)) // 1000 if a.nodes else int(mm.group(4))), int(mm.group(1))
    last = r.stdout.strip().splitlines()[-1].split() if r.stdout.strip() else []
    if found is None and len(last) >= 5 and int(last[1]) > 29000:
        found, depth = (int(last[3]) // 1000 if a.nodes else int(last[4])), int(last[2])
    return moves, k, src, found, depth, last[0] if last else "?"


with Pool(a.j) as pool:
    res = pool.map(run, pos)

cap = a.nodes // 500 if a.nodes else a.ms * 2
logs = [math.log2(max(1, r[3] if r[3] is not None else cap)) for r in res]
u1, u3 = (a.nodes // 3000, a.nodes // 1000) if a.nodes else (1000, 3000)
n1 = sum(1 for r in res if r[3] is not None and r[3] <= u1)
n3 = sum(1 for r in res if r[3] is not None and r[3] <= u3)
nn = sum(1 for r in res if r[3] is not None)
unit = "k nodes" if a.nodes else "ms"
print(f"positions {len(res)} (M{a.min}-{a.max}) found <={u1}{unit} {n1} <={u3}{unit} {n3} all {nn}  mean log2 {unit} {sum(logs)/len(logs):.3f}  params '{a.params}' nodes {a.nodes}")
for lo in range(a.min, a.max + 1, 4):
    sub = [r for r in res if lo <= r[1] < lo + 4]
    if sub:
        print(f"  M{lo}-{lo+3}: {len(sub)} found {sum(1 for r in sub if r[3] is not None)}", flush=True)
if a.out:
    with open(a.out, "w") as fo:
        for r in res:
            fo.write(f"{r[0]}\t+M{r[1]}\t{r[2]}\t{r[3] if r[3] is not None else -1}\t{r[4] if r[4] is not None else -1}\t{r[5]}\n")
