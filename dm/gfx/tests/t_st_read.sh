#!/bin/bash
# t_st_read.c on the functions as they are in nr_exec.c; run from dm/gfx/tests
set -u; o=$(mktemp -d); trap 'rm -r "$o"' EXIT; f=${1:-../native/nr_exec.c}
awk '/^enum \{ ST_P = 1024/{p=1} /^static int g_end_line;/{p=0} p{print}' $f > $o/cut.inc
awk '/^static int st_place\(void\) \{/{p=1} /^int g_nr_sgsr_bind;/{p=0} p{print}' $f >> $o/cut.inc
awk '/^int nr_st_pass_next/{p=1} /^static int st_skip\(/{p=0} p{print}' $f >> $o/cut.inc
${CC:-gcc} -O1 -w -DCUT="\"$o/cut.inc\"" t_st_read.c -o $o/t || { echo "not built"; exit 1; }
r=0; DM_NR_ST_PLACE=1 $o/t || r=1; $o/t || r=1; exit $r
