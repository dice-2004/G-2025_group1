IFS=$'\t' read idx pos
r=$(echo "$pos" | G2_NODES=1000000 /home/user/work/wt_e4/engine/build/g2-test timed renju 20000 2>/dev/null | awk 'NF>=5{m=$1;v=$2} END{print m"\t"v}')
mv=$(echo "$r" | cut -f1)
c=$(echo "$pos" | /home/user/work/wt_e4/engine/build/g2-test candfeat renju | tr ' ' '\n' | grep "^$mv:")
echo -e "$idx\t$r\t$c"
