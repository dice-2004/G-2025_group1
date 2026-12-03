#!/usr/bin/env python3
"""局面ごとに、指定した手を打った後の局面を基準エンジン (既定: Rapfi 古典、ノード数で固定) で読み、
その手の値 (手を打った側から見た Rapfi の評価) を付ける。木の形の比べ (tree_stat.py) で 2 つのエンジンが違う手を選んだ局面の、どちらが良いかを見る。

  python3 bench/oracle_eval.py --pos positions.txt --moves a.jsonl b.jsonl --nodes 2000000 --out oracle.jsonl
"""
import argparse, json, os, queue, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from engine import Engine  # noqa: E402

RAPFI = os.environ.get("RAPFI_DIR", os.path.join(HERE, "..", "..", "rapfi-bin"))


def parse_eval(msgs):
    ev = None
    for m in msgs:
        if "Eval" in m and "|" in m:
            for part in m.split("|"):
                part = part.strip()
                if part.startswith("Eval"):
                    v = part.split()[1]
                    if v.startswith("+M") or v.startswith("M"):
                        ev = 30000 - int(v.lstrip("+M"))
                    elif v.startswith("-M"):
                        ev = -30000 + int(v[2:])
                    else:
                        ev = int(v)
    return ev


def search(moves, nodes):
    log = []
    e = Engine(os.path.join(RAPFI, "pbrain-rapfi"), cwd=RAPFI, name="oracle", log=log, pre_delay=0.05)
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info={"max_node": nodes})
        me = len(moves) % 2
        stones = [(x, y, 1 if (i % 2) == me else 2) for i, (x, y) in enumerate(moves)]
        x, y, _ = e.board(stones, time.monotonic() + 900)
        time.sleep(0.05)
    finally:
        e.close()
    msgs = [l[len("<oracle "):] for l in log if l.startswith("<oracle MESSAGE")]
    return (x, y), parse_eval(msgs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pos", required=True)
    ap.add_argument("--moves", nargs="+", required=True, help="tree_stat.py の出力 (idx と move を使う)")
    ap.add_argument("--nodes", type=int, default=2000000)
    ap.add_argument("--out", required=True)
    ap.add_argument("--only-diff", action="store_true", help="手が食い違う局面だけ")
    ap.add_argument("-j", type=int, default=3)
    a = ap.parse_args()
    pos = []
    for line in open(a.pos):
        line = line.split("#")[0].strip()
        if line:
            pos.append([tuple(int(v) for v in t.split(",")) for t in line.split()])
    mv = {}
    for f in a.moves:
        for l in open(f):
            d = json.loads(l)
            mv.setdefault(d["idx"], set()).add(tuple(d["move"]))
    done = set()
    if os.path.exists(a.out):
        for l in open(a.out):
            d = json.loads(l)
            done.add((d["idx"], tuple(d["move"])))
    jobs = []
    for i, ms in sorted(mv.items()):
        if a.only_diff and len(ms) < 2:
            continue
        for m in sorted(ms):
            if (i, m) not in done and m not in pos[i]:
                jobs.append((i, m))
    lock = threading.Lock()
    fout = open(a.out, "a")

    def job(t):
        i, m = t
        reply, ev = search(pos[i] + [m], a.nodes)
        d = {"idx": i, "move": list(m), "value": -ev if ev is not None else None, "reply": list(reply)}
        with lock:
            fout.write(json.dumps(d) + "\n")
            fout.flush()
    with ThreadPoolExecutor(a.j) as ex:
        list(ex.map(job, jobs))
    print("done", len(jobs))


if __name__ == "__main__":
    main()
