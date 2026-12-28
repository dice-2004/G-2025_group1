#!/usr/bin/env python3
"""15.88 の比べる相手 R-core (診断用 Rapfi + RAPFI_CORE=1) を段 C0〜C6 ごとに動かし、基準の表の材料を集める。

  cref.py run OUT.jsonl POS STAGES NODES [-P 4]
      POS: p24.txt 形式 (1 行に "x,y x,y ...") か、eqdepth の pos*.tsv.gz (pid \t ... \t 手順)。
      STAGES: C0,C1,...,C6,sw1 (カンマ区切り)。NODES: 1 局面のノード上限 (負なら -NODES の深さで止める)。
      1 局面ごとに新しいプロセスで読み、RAPFI_EBDUMP (節点の種類 × 残りの深さの数) と反復ごとの深さ・ノード数を残す。
環境: RCORE (pbrain-rapfi-core、既定 /home/user/rapfi-core/Rapfi/build/pbrain-rapfi)、RCORE_CWD (設定ファイルのない場所)。

段のビット (RAPFI_CABL。測定に使った版の G2 の p_cs_off と同じ番号。今の cs.inc にはない): C0 = 1 と 262144 以外を全部切る、C1 から順に戻す。
  1 葉の VCF、2 VCF での見切り、4 子の見切り、8 手数の枝刈り、32 一手だけの延長、64 null、128 fail high の削り、512 手ごとの削り (読み直しも)、
  16384 PV の深さの加減、32768 alpha が上がった後の浅く、65536 置換表の手の延長、131072 形のない手・遠い受けの枝刈り、262144 履歴と応手の加点。
"""
import sys, os, re, json, gzip, time, tempfile, subprocess
from multiprocessing import Pool
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
from engine import Engine

RCORE = os.environ.get('RCORE', '/home/user/rapfi-core/Rapfi/build/pbrain-rapfi')
RCORE_CWD = os.environ.get('RCORE_CWD', '/home/user/rapfi-bin')
ALL = 2 + 4 + 8 + 32 + 64 + 128 + 512 + 16384 + 32768 + 65536 + 131072
BACK = [('C1', 512), ('C2', 8 + 131072), ('C3', 2 + 4), ('C4', 64), ('C5', 32 + 65536), ('C6', 128 + 16384 + 32768)]
CABL = {'C0': ALL}
_v = ALL
for _n, _b in BACK:
    _v -= _b; CABL[_n] = _v
assert CABL['C6'] == 0
BASE = dict(RAPFI_SWAP='1', RAPFI_G2='0', RAPFI_BLW='12,12', RAPFI_ORDT='-1,0,0,1,1,3,3,3,6,6,12,12,24,24,96,384',
            RAPFI_ORDS='20000', RAPFI_ORDO='10000')

def stage_env(st):
    if st == 'sw1': return dict(RAPFI_SWAP='1', RAPFI_G2='0', RAPFI_ABL='0', RAPFI_CORE='0')
    e = dict(BASE); e['RAPFI_CORE'] = '1'; e['RAPFI_CABL'] = str(CABL[st]); return e

SP = re.compile(r'Depth (\d+)-(\d+) \| Eval ([+-]?M?\d+) \| Node (\d+(?:\.\d+)?)([KM]?)')

class EngineErr(Engine):
    """stderr をファイルに残す Engine (RAPFI_EBDUMP はプロセスの終わりに stderr へ出る)。"""
    def __init__(self, cmd, cwd, errf, env):
        import queue, threading, shlex
        self.pre_delay = 0.05; self.cmd = [cmd]; self.name = 'r'; self.log = []
        self.proc = subprocess.Popen(self.cmd, cwd=cwd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                     stderr=errf, text=True, bufsize=1, env=env)
        self.lines = queue.Queue()
        self.reader = threading.Thread(target=self._read, daemon=True); self.reader.start()

def val(v):
    if 'M' in v:
        k = int(v.replace('+', '').replace('-', '').replace('M', ''))
        return -(30000 - k) if v.startswith('-') else 30000 - k
    return int(v)

def search(moves, st, nodes):
    env = dict(os.environ); env.update(stage_env(st)); env['RAPFI_EBDUMP'] = '1'
    with tempfile.TemporaryFile('w+') as ef:
        e = EngineErr(RCORE, RCORE_CWD, ef, env)
        t0 = time.time()
        try:
            e.start(size=15, timeout_turn=900000, rule=4, extra_info={'max_depth': -nodes} if nodes < 0 else {'max_node': nodes})
            n = len(moves)
            x, y, _ = e.board([(a, b, 1 if (i % 2) == (n % 2) else 2) for i, (a, b) in enumerate(moves)], time.monotonic() + 1800)
            e.send('END')
            e.proc.wait(timeout=30)
        finally:
            try: e.proc.stdin.close()
            except Exception: pass
            try: e.close()
            except Exception: pass
        ef.seek(0); err = ef.read()
    it = []
    for l in e.log:
        m = SP.search(l)
        if m: it.append([int(m.group(1)), int(m.group(2)), val(m.group(3)), int(float(m.group(4)) * {'': 1, 'K': 1e3, 'M': 1e6}[m.group(5)])])
    eb = [list(map(float, l.split()[1:])) for l in err.splitlines() if l.startswith('EB ')]
    last = it[-1] if it else [0, 0, 0, 0]
    return dict(move=[x, y], score=last[2], depth=last[0], sel=last[1], nodes=last[3], ms=int((time.time() - t0) * 1000), it=it, eb=eb)

def load_pos(p):
    out = []
    if p.endswith('.gz'):
        for l in gzip.open(p, 'rt'):
            t = l.rstrip('\n').split('\t')
            out.append((t[0], [tuple(map(int, s.split(','))) for s in t[4].split()]))
    else:
        for i, l in enumerate(open(p)):
            if l.strip(): out.append((str(i), [tuple(map(int, s.split(','))) for s in l.split()]))
    return out

def job(a):
    pid, mv, st, nodes = a
    try: r = search(mv, st, nodes)
    except Exception as ex: r = dict(move=None, err=str(ex))
    return dict(pid=pid, eng='rc:' + st, st=st, d=0, nodes_lim=nodes, **r)

def main():
    a = sys.argv[1:]
    P = 4
    if '-P' in a: i = a.index('-P'); P = int(a[i + 1]); del a[i:i + 2]
    if a[0] == 'run':
        out, pos, stages, nodes = a[1], load_pos(a[2]), a[3].split(','), int(a[4])
        done = set()
        if os.path.exists(out):
            for l in open(out):
                r = json.loads(l)
                if r.get('move'): done.add((r['pid'], r['st'], r['nodes_lim']))
        jobs = [(pid, mv, st, nodes) for st in stages for pid, mv in pos if (pid, st, nodes) not in done]
        with Pool(P) as pool, open(out, 'a') as f:
            for r in pool.imap_unordered(job, jobs):
                f.write(json.dumps(r) + '\n'); f.flush()
    elif a[0] == 'stages':
        for k, v in CABL.items(): print(k, v)

if __name__ == '__main__':
    main()
