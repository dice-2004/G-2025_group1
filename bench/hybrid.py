#!/usr/bin/env python3
"""2 つのエンジンを局面の条件で切り替える Gomocup エンジン (測定用)。どの局面で G2 が損をしているかを、
「その局面だけ相手 (Rapfi) の手を借りたら勝率がどれだけ戻るか」で調べる。

  hybrid.py --a "<cmd>" --a-info max_node=300000 --b "<cmd>" --switch ply:16
    手数 (開局を含む盤上の石の数) が 16 未満は A、以上は B が手を決める
  --switch mod:2   (石の数の偶奇などの拡張用)

ログ: 環境変数 HYBRID_LOG にファイル名を渡すと、どちらが打ったかを 1 行ずつ追記する。
"""
import argparse, os, shlex, subprocess, sys, threading, queue, time


class Eng:
    def __init__(self, cmd, info, pre_delay):
        self.p = subprocess.Popen(shlex.split(cmd), cwd=os.path.dirname(shlex.split(cmd)[0]) or None, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
        self.q = queue.Queue()
        threading.Thread(target=self._rd, daemon=True).start()
        self.info = info
        self.pre_delay = pre_delay

    def _rd(self):
        for l in self.p.stdout:
            self.q.put(l.rstrip("\r\n"))
        self.q.put(None)

    def send(self, s):
        self.p.stdin.write(s + "\n")
        self.p.stdin.flush()

    def resp(self):
        while True:
            l = self.q.get()
            if l is None:
                raise SystemExit("engine exited")
            u = l.strip().upper()
            if not u or u.startswith(("MESSAGE", "DEBUG", "UNKNOWN")):
                continue
            return l.strip()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--a", required=True)
    ap.add_argument("--a-info", nargs="*", default=[])
    ap.add_argument("--b", required=True)
    ap.add_argument("--b-info", nargs="*", default=[])
    ap.add_argument("--switch", required=True)
    a = ap.parse_args()
    kind, arg = a.switch.split(":")
    E = [Eng(a.a, a.a_info, 0.05), Eng(a.b, a.b_info, 0.05)]
    moves = []   # (x, y, who) who: 1 = 自分, 2 = 相手
    log = os.environ.get("HYBRID_LOG")

    def choose():
        n = len(moves)
        if kind == "ply":
            return 0 if n < int(arg) else 1
        if kind == "plyrange":   # lo-hi: この範囲だけ B
            lo, hi = map(int, arg.split("-"))
            return 1 if lo <= n < hi else 0
        return 0

    def think():
        k = choose()
        e = E[k]
        time.sleep(e.pre_delay)
        e.send("BOARD")
        for x, y, w in moves:
            e.send("%d,%d,%d" % (x, y, w))
        e.send("DONE")
        r = e.resp()
        x, y = (int(v) for v in r.split(","))
        if log:
            with open(log, "a") as f:
                f.write("%d %d\n" % (len(moves), k))
        moves.append((x, y, 1))
        print("%d,%d" % (x, y), flush=True)

    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        u = line.upper()
        if u.startswith("START") or u.startswith("RESTART"):
            moves.clear()
            ok = True
            for e in E:
                e.send(line if u.startswith("START") else "RESTART")
                ok = ok and e.resp().upper().startswith("OK")
                for kv in e.info:
                    k, v = kv.split("=")
                    e.send("INFO %s %s" % (k, v))
            print("OK" if ok else "ERROR start", flush=True)
        elif u.startswith("INFO"):
            parts = line.split()
            for e in E:
                if len(parts) >= 2 and any(kv.split("=")[0] == parts[1] for kv in e.info):
                    continue
                e.send(line)
        elif u.startswith("BEGIN"):
            think()
        elif u.startswith("TURN"):
            x, y = (int(v) for v in line.split()[1].split(","))
            moves.append((x, y, 2))
            think()
        elif u.startswith("BOARD"):
            moves.clear()
            for l2 in sys.stdin:
                l2 = l2.strip()
                if l2.upper().startswith("DONE"):
                    break
                x, y, w = (int(v) for v in l2.split(","))
                moves.append((x, y, w))
            think()
        elif u.startswith("END"):
            for e in E:
                try:
                    e.send("END")
                except Exception:
                    pass
            break
        elif u.startswith("ABOUT"):
            print('name="hybrid"', flush=True)
        else:
            print("UNKNOWN", flush=True)


if __name__ == "__main__":
    main()
