#!/bin/bash
# cmp.sh ref.txt test.txt : compares hashes by case index
awk 'NR==FNR{h[$1]=$2;next}{n++; if(h[$1]==$2)s++; else {d++; print "DIFF",$0}} END{print "cases",n,"same",s+0,"differ",d+0}' $1 $2
