#!/bin/bash
# Scarlet / Violet's automatic resolution as a whole (t_pal_res.c): the renderer's part is cut out of native/nr_tex.c as it is.   bash t_pal_res.sh      (SAY=1: its log lines too)
set -e; cd "$(dirname "$0")"; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT; S=${SRC:-../native/nr_tex.c}
{ sed -n '/^static float g_res_cur = -1/,/^static int g_shadow_half;/p' $S; sed -n '/^void nr_res_auto(int on) {/,/^}/p' $S
  awk "/^\/\/ The automatic scale: the GPU's time per frame/ { on = 1 } /^void nr_res_frame/ { last = 1 } on { print } last && /^}/ { exit }" $S; } > $O/res_part.inc
grep -q '^void nr_res_frame' $O/res_part.inc || { echo "nr_tex.c: the piece was not found"; exit 1; }
${CC:-cc} -O2 -g -Wall -Wno-unused-function -I$O -I../native $DEFS -o $O/t t_pal_res.c -lm
$O/t
