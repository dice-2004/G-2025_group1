cd /home/user/work/rb
: > c1.tsv; : > c2.tsv
cat ch.tsv | MS=5000 xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 375000 ""' >> c1.tsv
cat ch.tsv | MS=5000 xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 375000 rs_p1=2,rs_p1d=2' >> c2.tsv
touch run2.done
