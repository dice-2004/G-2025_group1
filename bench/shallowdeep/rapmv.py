import sys,time,re
sys.path.insert(0,'/home/user/G-2025_group1/bench'); sys.path.insert(0,'/home/user/G-2025_group1/engine/tests')
import match; from engine import Engine; from rules import RULE_GOMOCUP_CODE
from multiprocessing import Pool
N=int(sys.argv[1])
def lab(line):
    d=match.resolve_engine("rapfi", match.load_registry()); log=[]
    e=Engine(d["cmd"],cwd=d.get("cwd"),name="rapfi",log=log,pre_delay=0.05)
    mv=[tuple(map(int,t.split(','))) for t in line.split()]
    try:
        e.start(15,600000,RULE_GOMOCUP_CODE['renju'],{'max_node':N})
        n=len(mv); st=[(x,y,1 if (i%2)==(n%2) else 2) for i,(x,y) in enumerate(mv)]
        x,y,_=e.board(st,time.monotonic()+120)
    except Exception: return "error error"
    finally: e.close()
    ev='None'
    for l in log:
        m=re.search(r"Eval ([-+]?M?\d+)",l)
        if m: ev=m.group(1)
    return f"{x},{y} {ev}"
L=[l.strip() for l in open(sys.argv[2]) if l.strip()]
with Pool(int(__import__('os').environ.get('J','2'))) as p, open(sys.argv[3],'w') as f:
    for r in p.imap(lab,L): f.write(r+'\n'); f.flush()
