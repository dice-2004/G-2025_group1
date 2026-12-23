cd /home/user/work/rb
cut -f1 j_g10.tsv | sort > /tmp/hv
awk -F'\t' 'NR==FNR{h[$1]=1;next} !($1 in h)' /tmp/hv jpos.tsv | MS=20000 xargs -P4 -d '\n' -I{} bash -c 'printf "%s\n" "{}" | bash valp.sh 10000000 ""' >> j_g10.tsv
touch run3.done
