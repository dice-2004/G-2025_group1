#!/usr/bin/env python3
"""木の形の比べ: 同じ局面集を G2 (pbrain-g2-tstat) と表なし Rapfi (bench/rapfi_tstat.patch を当てたもの) に読ませ、
1 局面 1 行の集計 (JSON) を集める。

  python3 bench/tree_stat.py run  --pos positions.txt --eng "g2:engine/build/pbrain-g2-tstat" --tc 1000 --out g2.jsonl
  python3 bench/tree_stat.py run  --pos positions.txt --eng "rapfi:/path/rapfi-tl.sh" --nodes 300000 --out rp.jsonl
  python3 bench/tree_stat.py report g2.jsonl rp.jsonl

局面集は 1 行 1 局面 ("x,y x,y ..." 黒から順)。集計の形は engine/src/search.c の TStat を参照。
"""
import argparse, json, os, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from engine import Engine  # noqa: E402

TYPES = ["F", "T", "N"]      # 相手の五の点 / 相手の達四の点 (活三) / 普通
CLS = ["own4", "own3", "def", "quiet"]


def parse_ply(row):
    """row: [q, (node, ttcut, exp, cut, cutn*4, (mv, sub)*4) * 3]"""
    out = {"q": row[0]}
    for t in range(3):
        o = 1 + t * 16
        d = {"node": row[o], "ttcut": row[o + 1], "exp": row[o + 2], "cut": row[o + 3], "cutn": row[o + 4:o + 8],
             "mv": [row[o + 8 + 2 * k] for k in range(4)], "sub": [row[o + 9 + 2 * k] for k in range(4)]}
        out[TYPES[t]] = d
    return out


def run_one(kind, cmd, moves, tc, nodes, extra_info, env_key):
    fd, path = tempfile.mkstemp(suffix=".jsonl")
    os.close(fd)
    env = dict(os.environ)
    env[env_key] = path
    e = None
    try:
        e = Engine.__new__(Engine)
        # Engine は env を渡せないので、ここで同じ形で起動する
        import queue
        e.pre_delay = 0.05 if kind == "rapfi" else 0.0
        e.cmd = cmd.split()
        e.name = kind
        e.log = None
        e.proc = subprocess.Popen(e.cmd, cwd=os.path.dirname(e.cmd[0]) or None, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL, text=True, bufsize=1, env=env)
        e.lines = queue.Queue()
        e.reader = threading.Thread(target=e._read, daemon=True)
        e.reader.start()
        info = dict(extra_info)
        if nodes:
            info["max_node"] = nodes
        e.start(size=15, timeout_turn=tc, rule=4, extra_info=info)
        me = len(moves) % 2  # 0 = 黒番
        stones = [(x, y, 1 if (i % 2) == me else 2) for i, (x, y) in enumerate(moves)]
        x, y, sec = e.board(stones, time.monotonic() + tc / 1000 * 5 + 60)
        time.sleep(0.05)
        e.close()
        e = None
        with open(path) as f:
            lines = [l for l in f if l.strip()]
        if not lines:
            return {"move": [x, y], "sec": sec, "nostat": True}
        d = json.loads(lines[-1])
        d["move"] = [x, y]
        d["sec"] = sec
        return d
    finally:
        if e is not None:
            try:
                e.proc.kill()
            except Exception:
                pass
        os.unlink(path)


def cmd_run(a):
    pos = []
    for line in open(a.pos):
        line = line.split("#")[0].strip()
        if not line:
            continue
        pos.append([tuple(int(v) for v in t.split(",")) for t in line.split()])
    kind, cmd = a.eng.split(":", 1)
    env_key = "G2_TSTAT" if kind == "g2" else "RAPFI_TSTAT"
    extra = {}
    for kv in a.info or []:
        k, v = kv.split("=")
        extra[k] = v
    done = {}
    if os.path.exists(a.out) and a.resume:
        for l in open(a.out):
            d = json.loads(l)
            done[d["idx"]] = d
    lock = threading.Lock()
    fout = open(a.out, "a" if a.resume else "w")

    def job(i):
        if i in done:
            return
        d = run_one(kind, cmd, pos[i], a.tc, a.nodes, extra, env_key)
        d["idx"] = i
        d["eng_spec"] = a.eng
        with lock:
            fout.write(json.dumps(d) + "\n")
            fout.flush()
            if not a.quiet:
                print("%d/%d %s nodes %s depth %s move %s %.2fs" % (i + 1, len(pos), kind, d.get("nodes"), d.get("depth"), d["move"], d["sec"]), flush=True)

    with ThreadPoolExecutor(a.j) as ex:
        list(ex.map(job, range(len(pos))))


def agg(path, skip_small=1000):
    tot = None
    n = 0
    rows = []
    for l in open(path):
        d = json.loads(l)
        if d.get("nostat") or d["nodes"] < skip_small:
            continue
        rows.append(d)
    return rows


def cmd_report(a):
    for path in a.files:
        rows = agg(path)
        if not rows:
            print(path, "no rows")
            continue
        N = len(rows)
        nodes = sum(d["nodes"] for d in rows)
        print("== %s: %d positions, nodes/pos %.0f, depth %.2f" % (path, N, nodes / N, sum(d["depth"] for d in rows) / N))
        P = [[parse_ply(r) for r in d["ply"]] for d in rows]
        # 手数ごと
        print(" ply  %%leaf  %%F  %%T  %%N | N:ttcut%% exp→moves/exp  cut1st%% | N moves own4/own3/def/quiet %% | subtree%% own4/own3/def/quiet | T moves/exp")
        allq = sum(p[k]["q"] for p in P for k in range(64))
        alln = sum(p[k][t]["node"] for p in P for k in range(64) for t in TYPES)
        tot = allq + alln + sum(d.get("v", 0) for d in rows)
        for k in range(0, a.maxply):
            q = sum(p[k]["q"] for p in P)
            nt = {t: sum(p[k][t]["node"] for p in P) for t in TYPES}
            if q + sum(nt.values()) == 0:
                continue
            NN = {f: sum(p[k]["N"][f] for p in P) for f in ("node", "ttcut", "exp", "cut")}
            mvN = [sum(p[k]["N"]["mv"][c] for p in P) for c in range(4)]
            subN = [sum(p[k]["N"]["sub"][c] for p in P) for c in range(4)]
            cutn = [sum(p[k]["N"]["cutn"][c] for p in P) for c in range(4)]
            mvT = sum(sum(p[k]["T"]["mv"]) for p in P)
            expT = sum(p[k]["T"]["exp"] for p in P)
            sm = sum(mvN) or 1
            ss = sum(subN) or 1
            print("%3d %6.1f %5.1f %5.1f %5.1f | %5.1f %6.2f %5.1f | %4.1f/%4.1f/%4.1f/%4.1f | %4.1f/%4.1f/%4.1f/%4.1f | %5.2f" % (
                k, 100 * q / tot, 100 * nt["F"] / tot, 100 * nt["T"] / tot, 100 * nt["N"] / tot,
                100 * NN["ttcut"] / max(1, NN["node"]), sum(mvN) / max(1, NN["exp"]), 100 * cutn[0] / max(1, NN["cut"]),
                *(100 * m / sm for m in mvN), *(100 * m / ss for m in subN), mvT / max(1, expT)))
        v = sum(d.get("v", 0) for d in rows)
        print("  totals: leaf %.1f%%  vcf-nodes %.1f%%  F %.1f%%  T %.1f%%  N %.1f%%" % (
            100 * allq / tot, 100 * v / tot, *(100 * sum(p[k][t]["node"] for p in P for k in range(64)) / tot for t in TYPES)))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    r = sub.add_parser("run")
    r.add_argument("--pos", required=True)
    r.add_argument("--eng", required=True, help="g2:<cmd> or rapfi:<cmd>")
    r.add_argument("--tc", type=int, default=1000)
    r.add_argument("--nodes", type=int, default=0)
    r.add_argument("--info", nargs="*")
    r.add_argument("--out", required=True)
    r.add_argument("-j", type=int, default=3)
    r.add_argument("--resume", action="store_true")
    r.add_argument("--quiet", action="store_true")
    p = sub.add_parser("report")
    p.add_argument("files", nargs="+")
    p.add_argument("--maxply", type=int, default=30)
    a = ap.parse_args()
    if a.cmd == "run":
        cmd_run(a)
    elif a.cmd == "report":
        cmd_report(a)
    else:
        ap.print_help()


if __name__ == "__main__":
    main()
