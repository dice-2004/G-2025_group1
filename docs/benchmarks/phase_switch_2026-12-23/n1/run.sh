cd /home/user/work/n1
cp /home/user/work/wt_e4/engine/build/g2-tss ./g2-tss
nl -ba -nln all_in.txt | sed 's/ *\t/\t/' > all_id.txt
: > out.tsv
cat all_id.txt | xargs -P4 -d '\n' -I{} bash -c 'l="{}"; id=${l%%	*}; p=${l#*	}; r=$(echo "$p" | ./g2-tss free renju 100000); echo -e "$id\t$r"' >> out.tsv
touch run.done
