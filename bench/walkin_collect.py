#!/usr/bin/env python3
"""G2 が負けた対局から「歩いて詰みに入った」局面を集める (受けの読みの物差し用、THINKING_LOG 16.40)。

各対局で、負けた側 (G2) の手を終わりから遡って古典 Rapfi で調べ、
「打つ前は Rapfi から見て詰まされていない」のに「打った後は相手に詰みが読み切れる」最初の手を探す。
出力 (1 行 1 局面、タブ区切り): 打つ前の手順 / G2 の手 / Rapfi の最善手 / 打つ前の評価 / 出どころ

  python3 bench/walkin_collect.py --games res/*/games.jsonl --g2-prefix rfu --nodes 1000000 --max 400 -j 4 > walkin.tsv
"""
import argparse, json, os, re, sys, time
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from engine import Engine  # noqa: E402

RAPFI = os.environ.get("RAPFI_DIR", os.path.join(HERE, "..", "..", "rapfi-bin"))
EV = re.compile(r"Eval ([+-]?M?\d+)")
NODE = re.compile(r"Node (\d+(?:\.\d+)?)([KM]?)")


def rapfi(moves, nodes):
    """(評価 (手番側), 手, 読んだノード数)。詰みは ±30000 − 手数"""
    log = []
    e = Engine(os.path.join(RAPFI, "pbrain-rapfi"), cwd=RAPFI, name="r", log=log, pre_delay=0.05)
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info={"max_node": nodes})
        n = len(moves)
        x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 600)
    finally:
        e.close()
    ev, nn = None, 0
    for l in log:
        m = EV.search(l)
        if m:
            v = m.group(1)
            ev = (30000 - int(v.lstrip("+M"))) if v.lstrip("+").startswith("M") else (-30000 + int(v[2:])) if v.startswith("-M") else int(v)
        m = NODE.search(l)
        if m:
            nn = float(m.group(1)) * {"": 1, "K": 1e3, "M": 1e6}[m.group(2)]
    return ev, (x, y), nn


def value_after(moves, nodes):
    """moves の最後の手を打った側から見た値。相手がすぐ返す (強制の受け) 局面は先へ進めて読み直す"""
    pos, sign = list(moves), -1
    for _ in range(12):
        ev, mv, nn = rapfi(pos, nodes)
        if ev is None:
            return None
        if abs(ev) >= 29000 or nn >= nodes / 20:
            return sign * ev
        pos.append(mv)
        sign = -sign
    return sign * ev


def scan(args):
    g, prefix, nodes, src = args
    mv = [tuple(m) for m in g["opening"] + g["moves"]]
    g2_black = g["black"].startswith(prefix)
    me = "black" if g2_black else "white"
    if g["winner"] == me or g["reason"] != "five":
        return None
    idxs = [k for k in range(len(g["opening"]), len(mv)) if (k % 2 == 0) == g2_black]
    # 終わりから遡る: 打った後が詰み (相手の勝ち) の間は戻り、詰みでなくなった所の次の手が「詰みに入った手」
    found = None
    for k in reversed(idxs):
        v = value_after(mv[:k + 1], nodes)
        if v is None and k == idxs[-1]:
            v = -30000   # 相手が五を打てる局面: Rapfi は評価を出さずに返す
        if v is None:
            return None
        if v <= -29000:
            found = k
            continue
        break
    if found is None:
        return None
    before, bm, _ = rapfi(mv[:found], nodes)
    if before is None or before <= -29000 or bm == mv[found]:
        return None
    return "\t".join([" ".join("%d,%d" % m for m in mv[:found]), "%d,%d" % mv[found], "%d,%d" % bm, str(before), src])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--games", nargs="+", required=True)
    ap.add_argument("--g2-prefix", required=True)
    ap.add_argument("--nodes", type=int, default=1000000)
    ap.add_argument("--max", type=int, default=400, help="調べる負けた対局の数")
    ap.add_argument("-j", type=int, default=4)
    a = ap.parse_args()
    jobs = []
    for f in a.games:
        for l in open(f):
            g = json.loads(l)
            g2_black = g["black"].startswith(a.g2_prefix)
            if g["winner"] != ("black" if g2_black else "white") and g["reason"] == "five":
                jobs.append((g, a.g2_prefix, a.nodes, "%s#%s" % (os.path.basename(os.path.dirname(f)), g["id"])))
    jobs = jobs[: a.max]
    with Pool(a.j) as p:
        for r in p.imap(scan, jobs):
            if r:
                print(r, flush=True)


if __name__ == "__main__":
    main()
