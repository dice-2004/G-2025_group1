#!/usr/bin/env python3
# Gomocup proxy for G2 that changes its per-move time by ply (15.70 PC gate).
# usage: g2sw.py BINARY N MS_EARLY MS_LATE : timeout_turn = MS_EARLY for plies <= N, MS_LATE after.
import sys, subprocess, threading, re
binary, N, ms_e, ms_l = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
p = subprocess.Popen([binary], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
stones = [0]
MOVE = re.compile(r'^\s*\d+\s*,\s*\d+\s*$')
def out():
    for line in p.stdout:
        if MOVE.match(line): stones[0] += 1
        sys.stdout.write(line); sys.stdout.flush()
threading.Thread(target=out, daemon=True).start()
def send(s): p.stdin.write(s + '\n'); p.stdin.flush()
def settime():
    ply = stones[0] + 1
    send('INFO timeout_turn %d' % (ms_e if ply <= N else ms_l))
board = None
for line in sys.stdin:
    s = line.strip(); u = s.upper()
    if board is not None:
        if u == 'DONE':
            stones[0] = len(board); settime()
            send('BOARD'); [send(b) for b in board]; send('DONE'); board = None
        else: board.append(s)
        continue
    if u == 'BOARD': board = []; continue
    if u.startswith('START') or u.startswith('RESTART'): stones[0] = 0
    if u == 'BEGIN': stones[0] = 0; settime()
    elif u.startswith('TURN'): stones[0] += 1; settime()
    elif u.startswith('INFO TIMEOUT_TURN'): continue
    send(s)
    if u == 'END': break
p.wait()
