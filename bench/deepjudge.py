#!/usr/bin/env python3
"""対局の全局面を古典 Rapfi で複数のノード数で評価し、両者の全ての手の「損」を表にする (THINKING_LOG 15.63)。

  python3 bench/deepjudge.py games.jsonl --name G2NAME --pick 30 --seed 1 --nodes 3000000,10000000 -j 4 > moves.tsv

各局面 (開局の後から終局の 1 手前まで) を 1 回ずつ評価し (engine/cache/judge_<nodes>.tsv に保存)、
手 k の損 = 打つ前の評価 (打つ側から) − 打った後の評価 (打つ側から = −次の局面の評価) とする。詰みは ±20000。
出力: 対局 id, G2 の結果 (W/L/D), 手数 (1 始まり), 打った側 (g2/opp), 色, 打った手, 各ノード数の (最善手, 前, 後, 損)。
負け局だけでなく勝ち・引き分けの局と相手の手も同じ判定にかけるので、選び方の偏りを比べられる。
判定は古典 Rapfi (表あり) だけで、NNUE の評価値・指し手は使わない。結果は分析にだけ使う (重みの学習や開局ブックには使わない)。
"""
import argparse, json, os, random, sys
from argparse import Namespace
from multiprocessing import Pool

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "engine", "tests"))
import rapfi_label  # noqa: E402


def val(ev):
    if ev in ("None", "error", None):
        return None
    if "M" in ev:
        return -20000 if ev.startswith("-") else 20000
    return int(ev)


def lab(arg):
    nodes, key = arg
    rapfi_label.ARGS = Namespace(rule="renju", nodes=nodes)
    return rapfi_label.label(key)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("games")
    ap.add_argument("--name", required=True, help="G2 の対局名 (games.jsonl の black/white)")
    ap.add_argument("--pick", type=int, default=0, help="この局数を選ぶ (0 = 全部)。負け:それ以外 を全体の比のまま、ただしそれ以外を最低 --min-other 局")
    ap.add_argument("--min-other", type=int, default=8)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--ids", default="", help="対局 id をカンマ区切りで指定 (--pick より優先)")
    ap.add_argument("--nodes", default="3000000,10000000")
    ap.add_argument("-j", type=int, default=4)
    a = ap.parse_args()
    nodes = [int(x) for x in a.nodes.split(",")]
    games = [json.loads(l) for l in open(a.games)]
    def res(g):
        me = "black" if g["black"] == a.name else "white"
        w = g.get("winner")
        return me, ("D" if w in (None, "draw") else "W" if w == me else "L")
    if a.ids:
        want = set(int(x) for x in a.ids.split(","))
        games = [g for g in games if g["id"] in want]
    elif a.pick:
        rnd = random.Random(a.seed)
        lost = [g for g in games if res(g)[1] == "L"]
        other = [g for g in games if res(g)[1] != "L"]
        no = min(len(other), max(a.min_other, round(a.pick * len(other) / len(games))))
        games = rnd.sample(lost, a.pick - no) + rnd.sample(other, no)
    keys = []
    for g in games:
        mv = ["%d,%d" % tuple(m) for m in g["opening"] + g["moves"]]
        for i in range(len(g["opening"]), len(mv)):
            keys.append(" ".join(mv[:i]))
    cache = {}
    for n in nodes:
        path = os.path.join(HERE, "..", "engine", "cache", "judge_%d.tsv" % n)
        c = {}
        if os.path.exists(path):
            for l in open(path):
                k, v = l.rstrip("\n").split("\t")
                c[k] = v
        todo = [k for k in dict.fromkeys(keys) if k not in c]
        print("nodes %d: %d positions to label (cached %d)" % (n, len(todo), len(c)), file=sys.stderr)
        if todo:
            with Pool(a.j) as pool, open(path, "a") as f:
                for k, v in zip(todo, pool.imap(lab, [(n, k) for k in todo])):
                    c[k] = v
                    f.write("%s\t%s\n" % (k, v))
                    f.flush()
        cache[n] = c
    hdr = ["id", "result", "ply", "mover", "color", "move"]
    for n in nodes:
        hdr += ["best_%d" % n, "before_%d" % n, "after_%d" % n, "loss_%d" % n]
    print("\t".join(hdr))
    for g in games:
        me, r = res(g)
        mv = ["%d,%d" % tuple(m) for m in g["opening"] + g["moves"]]
        for i in range(len(g["opening"]), len(mv) - 1):
            color = "black" if i % 2 == 0 else "white"
            row = [str(g["id"]), r, str(i + 1), "g2" if color == me else "opp", color, mv[i]]
            for n in nodes:
                b = cache[n][" ".join(mv[:i])].split()
                af = cache[n][" ".join(mv[:i + 1])].split()
                vb = val(b[0]) if b else None
                va = val(af[0]) if af else None
                va = None if va is None else -va
                row += [b[1] if len(b) > 1 else "-", str(vb), str(va), "-" if vb is None or va is None else str(vb - va)]
            print("\t".join(row))


if __name__ == "__main__":
    main()
