#!/usr/bin/env python3
"""Rapfi の評価値で「互角に近い」開局を選んでファイルに書き出す。

ランダム開局は黒が勝ちすぎて (特に freestyle)、先後入替をしても強さの差が
測りにくい。そこで Rapfi に局面を評価させ、|Eval| が閾値以下のものだけ残す。

例:
  python3 bench/gen_openings.py --rule renju --count 40 --out bench/openings/renju_balanced.txt
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match  # noqa: E402
from engine import Engine  # noqa: E402
from rules import BLACK, N, RULE_GOMOCUP_CODE, Referee, renju_forbidden_reason  # noqa: E402

EVAL_RE = re.compile(r"Eval ([+-]?M?\d+)")


def evaluate(engine_def, moves, rule, nodes):
    eng = Engine(engine_def["cmd"], cwd=engine_def.get("cwd"), name="eval", pre_delay=0.05)
    log = []
    eng.log = log
    try:
        eng.start(N, 10000, RULE_GOMOCUP_CODE[rule], {"max_node": nodes})
        stones = []
        to_move = BLACK if len(moves) % 2 == 0 else 3 - BLACK
        for i, (x, y) in enumerate(moves):
            c = BLACK if i % 2 == 0 else 3 - BLACK
            stones.append((x, y, 1 if c == to_move else 2))
        import time
        eng.board(stones, time.monotonic() + 60)
    finally:
        eng.close()
    ev = None
    for line in log:
        m = EVAL_RE.search(line)
        if m:
            ev = m.group(1)
    if ev is None:
        return None
    if "M" in ev:
        return 100000 if not ev.startswith("-") else -100000
    v = int(ev)
    # Rapfi の評価は手番側から見た値。黒視点に直す
    return v if len(moves) % 2 == 0 else -v


def sym_key(moves):
    """盤の 8 通りの対称で同じになる開局を同一視するキー (黒石・白石の集合)"""
    c = N // 2
    keys = []
    for t in range(8):
        pts = []
        for x, y in moves:
            dx, dy = x - c, y - c
            if t & 1:
                dx = -dx
            if t & 2:
                dy = -dy
            if t & 4:
                dx, dy = dy, dx
            pts.append((dx, dy))
        keys.append((tuple(sorted(pts[0::2])), tuple(sorted(pts[1::2]))))
    return min(keys)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rule", default="renju", choices=["freestyle", "standard", "renju"])
    ap.add_argument("--count", type=int, default=40)
    ap.add_argument("--moves", type=int, nargs="+", default=[3, 4, 5])
    ap.add_argument("--radius", type=int, default=3)
    ap.add_argument("--threshold", type=int, default=120, help="黒視点 |Eval| の上限")
    ap.add_argument("--nodes", type=int, default=300000)
    ap.add_argument("--engine", default="rapfi")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--verify-nodes", type=int, default=0,
                    help=">0 なら残した候補をこのノード数でも評価し、両方で閾値以内のものだけ残す")
    ap.add_argument("--pre-nodes", type=int, default=0, help=">0 なら先にこのノード数で評価し、--pre-threshold を超える候補を捨てる (速くするため)")
    ap.add_argument("--pre-threshold", type=int, default=150)
    ap.add_argument("--exclude", nargs="*", default=[], help="この開局ファイルのどれかと (盤の対称も含めて) 同じ開局を除く")
    ap.add_argument("--jobs", type=int, default=1, help="並列に評価するエンジン数")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    eng = match.resolve_engine(args.engine, match.load_registry())
    used = set()
    for path in args.exclude:
        for line in open(path):
            pts = line.split("#")[0].split()
            if pts:
                used.add(sym_key([tuple(int(v) for v in p.split(",")) for p in pts]))
    found = []
    tried = 0
    stages = ([(args.pre_nodes, args.pre_threshold)] if args.pre_nodes > 0 else []) + [(args.nodes, args.threshold)]
    if args.verify_nodes > 0:
        stages.append((args.verify_nodes, args.threshold))

    def candidates():
        seed = args.seed
        while True:
            nm = args.moves[(seed - args.seed) % len(args.moves)]
            cand = match.random_openings(1, nm, seed, args.radius)[0]
            seed += 1
            # 開局途中で終局や禁じ手が無いこと
            ref = Referee(args.rule)
            ok = True
            for i, (x, y) in enumerate(cand):
                if args.rule == "renju" and i % 2 == 0 and renju_forbidden_reason(ref.board, x, y):
                    ok = False
                    break
                done, _, _ = ref.play(x, y)
                if done:
                    ok = False
                    break
            if ok and sym_key(cand) not in used:
                used.add(sym_key(cand))
                yield cand

    def judge(cand):
        evs = []
        for nodes, limit in stages:
            ev = evaluate(eng, cand, args.rule, nodes)
            evs.append(ev)
            if ev is None or abs(ev) > limit:
                return cand, evs, False
        return cand, evs, True

    from multiprocessing.pool import ThreadPool
    pool = ThreadPool(max(1, args.jobs))
    gen = candidates()
    while len(found) < args.count:
        for cand, evs, keep in pool.imap(judge, [next(gen) for _ in range(16 * max(1, args.jobs))]):
            tried += 1
            if len(found) >= args.count:
                break
            print("[%d tried, %d kept] %s eval(black)=%s %s" % (
                tried, len(found), " ".join("%d,%d" % m for m in cand), "/".join(str(e) for e in evs),
                "keep" if keep else "skip"), flush=True)
            if keep:
                found.append((cand, evs[-1]))
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w") as f:
        f.write("# rule=%s, Rapfi(%s, %d nodes%s) で |黒視点Eval|<=%d の開局。1行1開局、黒から順に x,y\n" % (
            args.rule, args.engine, args.nodes,
            (" と %d nodes の両方" % args.verify_nodes) if args.verify_nodes > 0 else "", args.threshold))
        for cand, ev in found:
            f.write("%s  # eval %+d\n" % (" ".join("%d,%d" % m for m in cand), ev))
    print("wrote", args.out, "(%d/%d kept)" % (len(found), tried))


if __name__ == "__main__":
    main()
