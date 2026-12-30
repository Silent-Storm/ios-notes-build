#!/usr/bin/env bash
cd "$(dirname "$0")/.." && { echo '// made from limits.txt by scripts/make-limits.sh; the program on the computer reads the same text'; printf 'static const char * const LIMITS_TEXT = R"LIM('; cat core/limits/limits.txt; echo ')LIM";'; } > core/limits/limits.h && cp core/limits/limits.txt home/limits.txt && mkdir -p home/train home/seed && cp train/{train.py,finish.sh,versions.txt} home/train/ && cp her/home-seed/* home/seed/ && python3 -c "
import re
t=open('core/room_loans.h',encoding='utf-8').read(); t=t[t.index('loan_words'):]
open('home/loans.txt','w',encoding='utf-8').write(''.join(a+'\t'+b+'\n' for a,b,c in re.findall(r'\{\"([^\"]*)\", *\"([^\"]*)\", *\"([^\"]*)\"\}',t)))"
