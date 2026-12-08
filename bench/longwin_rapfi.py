#!/usr/bin/env python3
"""長い勝ちの局面集 (bench/longwin.py と同じ書式) を Rapfi にノード数を決めて読ませ、詰みを返した数を数える。
部品の切り分け (bench/rapfi_ablation.patch の RAPFI_ABL のビット) を変えて、どの部品が長い勝ちを見つけているかを調べる (THINKING_LOG 16.46)。

  python3 bench/longwin_rapfi.py --set lw_set.txt --dir /home/user/rapfi-ablrun --swap 15 --abl 0,1,32 --nodes 1000000 --every 4
"""
import argparse, os, sys, time
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import walkin_collect as wc  # noqa: E402
from engine import Engine  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("--set", required=True)
ap.add_argument("--dir", default="/home/user/rapfi-ablrun")
ap.add_argument("--swap", default="15", help="RAPFI_SWAP (15 = 表なし)。空 = 元の表")
ap.add_argument("--abl", default="0")
ap.add_argument("--nodes", type=int, default=1000000)
ap.add_argument("--every", type=int, default=1)
ap.add_argument("-j", type=int, default=4)
a = ap.parse_args()

pos = []
for i, line in enumerate(open(a.set)):
    if line.startswith("#") or not line.strip() or i % a.every:
        continue
    f = line.rstrip("\n").split("\t")
    pos.append(([tuple(map(int, t.split(","))) for t in f[0].split()], int(f[1][2:])))


def work(args):
    abl, (moves, m) = args
    if a.swap:
        os.environ["RAPFI_SWAP"] = a.swap
    os.environ["RAPFI_ABL"] = str(abl)
    wc.RAPFI = a.dir
    t0 = time.monotonic()
    ev, mv, nn = wc.rapfi(moves, a.nodes)
    return abl, m, ev is not None and ev >= 29000, nn, time.monotonic() - t0


for abl in a.abl.split(","):
    with Pool(a.j) as pool:
        res = pool.map(work, [(abl, p) for p in pos])
    found = sum(1 for r in res if r[2])
    by = {}
    for r in res:
        k = (r[1] - 19) // 4 * 4 + 19
        by.setdefault(k, [0, 0])
        by[k][0] += 1
        by[k][1] += r[2]
    print(f"abl {abl:>6} nodes {a.nodes}: found {found}/{len(res)}  " + " ".join(f"M{k}:{v[1]}/{v[0]}" for k, v in sorted(by.items())), flush=True)
