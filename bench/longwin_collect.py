#!/usr/bin/env python3
"""対局の記録から「長い勝ち」の局面を集める (bench/longwin.py の局面集を作る。THINKING_LOG 16.46)。

勝った側が手番の局面を、終局の k 手前 (k = --plies の各値) で取り、古典 Rapfi (--nodes) に読ませる。
Rapfi が +M (詰み) を返し、その手数が --min..--max なら採る。出力は engine/tests/mates_renju.txt と同じ書式:
  手順<TAB>+M<手数><TAB>出典

  python3 bench/longwin_collect.py --games /home/user/diag/res/cur_*c/games.jsonl --winner rapfi \
      --plies 19,21,23,25,27,29,31 --nodes 2000000 -j 4 > longwin.txt
"""
import argparse, json, os, sys
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from walkin_collect import rapfi  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("--games", nargs="+", required=True)
ap.add_argument("--winner", default="rapfi", help="勝った側の名前の頭 (この側が攻め側の局面を取る)")
ap.add_argument("--rule", default="renju")
ap.add_argument("--plies", default="19,21,23,25,27,29,31")
ap.add_argument("--nodes", type=int, default=2000000)
ap.add_argument("--min", type=int, default=19)
ap.add_argument("--max", type=int, default=31)
ap.add_argument("--limit", type=int, default=100000)
ap.add_argument("-j", type=int, default=4)
a = ap.parse_args()

seen, jobs = set(), []
for path in a.games:
    tag = os.path.basename(os.path.dirname(path))
    for line in open(path):
        g = json.loads(line)
        if g.get("rule") != a.rule or g.get("reason") != "five" or g.get("winner") not in ("black", "white"):
            continue
        if not g[g["winner"]].startswith(a.winner):
            continue
        mv = [tuple(m) for m in g["opening"] + g["moves"]]
        for k in map(int, a.plies.split(",")):
            n = len(mv) - k   # 終局 (最後の手 = 五) の k 手前。勝った側の手番になるのは k が奇数のとき
            if n < 5 or k % 2 == 0:
                continue
            key = tuple(mv[:n])
            if key in seen:
                continue
            seen.add(key)
            jobs.append((mv[:n], f"{tag}#{g['id']}#k{k}"))
jobs = jobs[: a.limit]
print(f"# candidates {len(jobs)}", file=sys.stderr)


def work(job):
    moves, src = job
    ev, mv, nn = rapfi(moves, a.nodes)
    return moves, src, ev


with Pool(a.j) as pool:
    for moves, src, ev in pool.imap_unordered(work, jobs):
        if ev is None or ev < 29000:
            continue
        m = 30000 - ev
        if a.min <= m <= a.max:
            print(" ".join(f"{x},{y}" for x, y in moves) + f"\t+M{m}\t{src}", flush=True)
