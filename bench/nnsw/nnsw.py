#!/usr/bin/env python3
# Gomocup proxy for Rapfi NNUE that switches strength by move number (15.68).
# usage: nnsw.py MODE N  (MODE early: full strength for plies <= N, max_node LIMIT after; late: LIMIT for plies <= N, full after;
#                         full: always full; limit: always LIMIT). env NNSW_LIMIT (default 10000), NNSW_LOG (file).
import sys, subprocess, threading, os, re
mode, N = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 0
LIMIT = int(os.environ.get('NNSW_LIMIT', '10000'))
log = open(os.environ['NNSW_LOG'], 'a') if os.environ.get('NNSW_LOG') else None
p = subprocess.Popen(['/home/user/rapfi-nnue/pbrain-rapfi'], cwd='/home/user/rapfi-nnue', stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
stones = [0]
MOVE = re.compile(r'^\s*\d+\s*,\s*\d+\s*$')
def out():
    for line in p.stdout:
        if MOVE.match(line): stones[0] += 1
        sys.stdout.write(line); sys.stdout.flush()
threading.Thread(target=out, daemon=True).start()
def send(s): p.stdin.write(s + '\n'); p.stdin.flush()
def full(ply):
    if mode == 'full': return True
    if mode == 'limit': return False
    return (ply <= N) if mode == 'early' else (ply > N)
def setlimit():
    ply = stones[0] + 1; f = full(ply)
    send('INFO max_node %d' % (0 if f else LIMIT))
    if log: log.write('%d %s\n' % (ply, 'full' if f else LIMIT)); log.flush()
board = None
for line in sys.stdin:
    s = line.strip(); u = s.upper()
    if board is not None:
        if u == 'DONE':
            stones[0] = len(board); setlimit()
            send('BOARD'); [send(b) for b in board]; send('DONE'); board = None
        else: board.append(s)
        continue
    if u == 'BOARD': board = []; continue
    if u.startswith('START') or u.startswith('RESTART'): stones[0] = 0
    if u == 'BEGIN': stones[0] = 0; setlimit()
    elif u.startswith('TURN'): stones[0] += 1; setlimit()
    elif u.startswith('INFO MAX_NODE'): continue
    send(s)
    if u == 'END': break
p.wait()
