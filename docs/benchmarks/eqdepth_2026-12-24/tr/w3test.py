# 16.141: 踏み込みの手の後 (相手の番) で、相手の攻めの 1 手目を誰が選ぶか: 採点役 (sw1・G2 の 1000 万) の手、sw1 10 万、G2 10 万・100 万の手と値
import sys, json
sys.path.insert(0, '/home/user/repo/bench/eqdepth')
import eqd
P = eqd.read_pos('pos.tsv')
J = {}
for f in ['judge_m1.jsonl', 'judge_m2.jsonl', 'judge_rc.jsonl', 'judge_rc_m2.jsonl']:
    for l in open(f):
        r = json.loads(l); J[(r['pid'], r['key'], r['judge'])] = r
def c(m): return '%s%d' % (chr(65 + m[0]), m[1] + 1) if m else '-'
for l in open('tr/w1test.log'):
    t = l.split()
    if not t or not t[0].isdigit(): continue
    pid = int(t[0]); m = eval(l[l.index(') (') + 2: l.index(') judges') + 1])
    key = '%d,%d' % m
    jm = {j: (J.get((pid, key, j)) or {}) for j in ['g2', 'sw:0', 'rc']}
    out = ['judge ' + ' '.join('%s:%s(%s)' % (j, c(jm[j].get('move')), jm[j].get('score')) for j in jm)]
    for eng, n in [('sw:0', 100000), ('g2', 100000), ('g2', 1000000)]:
        r = eqd.eng_search(eng, P[pid] + [m], nodes=n)
        out.append('%s@%dk:%s(%s)' % (eng, n // 1000, c(r['move']), r['score']))
    print(pid, c(m), ' | '.join(out), flush=True)
