cd /home/user/work/rb
: > s1.tsv; : > s2.tsv
cat pos.tsv | MS=5000 xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 750000 ""' >> s1.tsv
cat pos.tsv | MS=5000 xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 750000 rs_p1=2,rs_p1d=2' >> s2.tsv
touch run1.done
