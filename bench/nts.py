#!/usr/bin/env python3
"""ノード数ごとの手の質を、2 つのエンジン (例: G2 と 表なし Rapfi) で局面ごとに比べる (探索の構造の差が、どんな局面で生まれるかを見る)。

1) 各局面を、各エンジンでノード数の上限を変えて読み、選んだ手を記録する (--budgets)。
2) 出てきた手を、基準エンジン (Rapfi 古典、--oracle-nodes) で打った後の局面を読んで値を付ける (oracle_eval.py と同じ方法)。
3) 局面ごとに「最善の値 − 選んだ手の値」(損) をノード数ごとに並べ、どちらがどのノード数で同じ質に届くかを比べる。

  python3 bench/nts.py --pos pos.txt --a "cmd:/path/pbrain-g2+p_vct_pct=0+p_ts_pct=0" --b rapfi-tl-n100k \
      --budgets 30000 60000 120000 240000 --out nts.jsonl -j 4

出力 (1 行 1 件、続きから再開できる): {"idx", "eng": "a"/"b", "nodes", "move"} と {"idx", "move", "value"}。
表なし Rapfi は上限に達した後に手を返さず止まることがあるので (THINKING_LOG 16.32)、20 秒で打ち切って欠けとして扱う。
"""
import argparse, json, os, sys, threading, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from engine import Engine, EngineError  # noqa: E402
from match import load_registry, resolve_engine  # noqa: E402
RAPFI_DIR = os.environ.get("RAPFI_DIR", os.path.join(HERE, "..", "..", "rapfi-bin"))


def parse_nodes(msgs):
    n = None
    for m in msgs:
        for part in m.split("|"):
            part = part.strip()
            if part.startswith("Node "):
                v = part.split()[1]
                mul = 1000 if v.endswith("K") else 1000000 if v.endswith("M") else 1
                try:
                    n = float(v.rstrip("KM")) * mul
                except ValueError:
                    pass
    return n


def oracle_value(moves, m, nodes, max_follow=12):
    """m を打った後の値 (打った側から見た Rapfi の評価)。相手が四を止めるだけの局面などで Rapfi がすぐ返す (読んだノードが少ない) ときは、
    その手を打って先の局面を読み直す (すぐ返す局面の評価は浅い読みの値で当てにならない、THINKING_LOG 16.39)。"""
    from oracle_eval import parse_eval
    pos = list(moves) + [m]
    sign = -1
    for _ in range(max_follow):
        log = []
        e = Engine(os.path.join(RAPFI_DIR, "pbrain-rapfi"), cwd=RAPFI_DIR, name="oracle", log=log, pre_delay=0.05)
        try:
            e.start(size=15, timeout_turn=600000, rule=4, extra_info={"max_node": nodes})
            me = len(pos) % 2
            stones = [(x, y, 1 if (i % 2) == me else 2) for i, (x, y) in enumerate(pos)]
            x, y, _ = e.board(stones, time.monotonic() + 900)
            time.sleep(0.05)
        finally:
            e.close()
        msgs = [l[len("<oracle "):] for l in log if l.startswith("<oracle MESSAGE")]
        ev, nn = parse_eval(msgs), parse_nodes(msgs)
        if ev is None:
            return None
        if abs(ev) >= 29000 or (nn is not None and nn >= nodes / 20):
            return sign * ev
        pos.append((x, y))
        sign = -sign
    return sign * ev


def think(edef, moves, nodes, wait=20.0):
    info = dict(edef.get("info", {}))
    info["max_node"] = nodes
    e = Engine(edef["cmd"], cwd=edef.get("cwd"), name=edef["name"], pre_delay=edef.get("pre_delay", 0.0))
    try:
        e.start(size=15, timeout_turn=600000, rule=4, extra_info=info)
        me = len(moves) % 2
        stones = [(x, y, 1 if (i % 2) == me else 2) for i, (x, y) in enumerate(moves)]
        x, y, _ = e.board(stones, time.monotonic() + wait)
        return [x, y]
    except EngineError:
        return None
    finally:
        try:
            e.close()
        except Exception:
            pass


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pos", required=True, help="1 行 1 局面 (x,y を空白で並べた手順)")
    ap.add_argument("--a", required=True)
    ap.add_argument("--b", required=True)
    ap.add_argument("--budgets", type=int, nargs="+", default=[30000, 60000, 120000, 240000])
    ap.add_argument("--oracle-nodes", type=int, default=2000000)
    ap.add_argument("--out", required=True)
    ap.add_argument("-j", type=int, default=4)
    a = ap.parse_args()
    reg = load_registry()
    engs = {"a": resolve_engine(a.a, reg), "b": resolve_engine(a.b, reg)}
    pos = []
    for line in open(a.pos):
        line = line.split("#")[0].strip()
        if line:
            pos.append([tuple(int(v) for v in t.split(",")) for t in line.split()])
    done, valued = set(), set()
    if os.path.exists(a.out):
        for l in open(a.out):
            d = json.loads(l)
            if "eng" in d:
                done.add((d["idx"], d["eng"], d["nodes"]))
            else:
                valued.add((d["idx"], tuple(d["move"])))
    lock = threading.Lock()
    fout = open(a.out, "a")

    def emit(d):
        with lock:
            fout.write(json.dumps(d) + "\n")
            fout.flush()

    jobs = [(i, k, n) for i in range(len(pos)) for k in ("a", "b") for n in a.budgets if (i, k, n) not in done]

    def job1(t):
        i, k, n = t
        emit({"idx": i, "eng": k, "nodes": n, "move": think(engs[k], pos[i], n)})
    with ThreadPoolExecutor(a.j) as ex:
        list(ex.map(job1, jobs))
    fout.flush()
    moves = {}
    for l in open(a.out):
        d = json.loads(l)
        if "eng" in d and d["move"]:
            moves.setdefault(d["idx"], set()).add(tuple(d["move"]))
    jobs2 = [(i, m) for i, ms in moves.items() for m in ms if (i, m) not in valued]

    def job2(t):
        i, m = t
        emit({"idx": i, "move": list(m), "value": oracle_value(pos[i], m, a.oracle_nodes)})
    with ThreadPoolExecutor(a.j) as ex:
        list(ex.map(job2, jobs2))
    print("done", len(jobs), len(jobs2))


if __name__ == "__main__":
    main()
