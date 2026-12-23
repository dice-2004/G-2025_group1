cd /home/user/work/n2
touch b_base.tsv gn.tsv
python3 - <<'P'
h={l.split('\t')[0] for l in open('b_base.tsv')}
open('b_todo.tsv','w').write(''.join(l for l in open('b_pos.tsv') if l.split('\t')[0] not in h))
P
cat b_todo.tsv | MS=5000 xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 3000000 ""' >> b_base.tsv
python3 - <<'P'
B={l.split('\t')[0]:l.split('\t')[2] for l in open('b_base.tsv')}
o=open('b_in.tsv','w')
for l in open('b_pos.tsv'):
    i,_,p=l.rstrip('\n').split('\t'); o.write(f'{i}\t{p}\t{B.get(i,"")}\n')
h={l.split('\t')[0] for l in open('gn.tsv')}
o=open('gn_todo.tsv','w')
for f in ('a_in.tsv','b_in.tsv'):
    for l in open(f):
        if l.split('\t')[0] not in h: o.write(l)
P
cat gn_todo.tsv | xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash gn.sh' >> gn.tsv
touch run.done
