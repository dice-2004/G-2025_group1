cd /home/user/work/rb
: > j_g10.tsv
cat jpos.tsv | MS=20000 xargs -P2 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 10000000 ""' >> j_g10.tsv &
python3 rq.py cl 3000000 j_cl.tsv
wait; touch run3.done
