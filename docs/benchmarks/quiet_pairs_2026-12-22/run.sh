#!/bin/bash
# run.sh TAG PARAMS NODES
while IFS= read -r line; do echo "$line" > /tmp/xq_in_$1_$(echo "$line"|cut -f1); done < set.tsv
ls /tmp/xq_in_$1_* | xargs -P ${J:-4} -I{} bash -c "./one.sh '$2' $3 < {}" | sort -n > res_$1.tsv
rm -f /tmp/xq_in_$1_*
awk -v t=$1 '{s[$3]++} END{printf "%s good %d bad %d other %d net %d\n", t, s[1], s[-1], s[0], s[1]-s[-1]}' res_$1.tsv
