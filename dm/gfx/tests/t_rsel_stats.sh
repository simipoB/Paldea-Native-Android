#!/bin/bash
# t_rsel_stats.c against the real wrappers of rsel_native_only.c and rsel_select.c
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -r "$T"' EXIT
for f in rsel_native_only rsel_select; do
  { echo '#define rsel_native() 1'; for n in stats args_stats use_stats bw; do
      grep -E "^void (nr|vk_mtl)_$n\\(.*;" ../rsel/$f.c || true
      awk -v n="void mtl_$n(" 'index($0,n)==1{on=1} on{print} on&&/}$/&&(/^}/||/^void.*}$/){exit}' ../rsel/$f.c; done; } > "$T/rsel_cut.h"
  printf 'typedef unsigned long u; void vk_mtl_stats(u *a, u *b) {} void vk_mtl_args_stats(u *a, u *b) {} void vk_mtl_use_stats(u *a, u *b) {} void vk_mtl_bw(u *a, u *b, u *c) {}' > "$T/vk.c"
  ${CC:-gcc} -O1 -w -I"$T" t_rsel_stats.c "$T/vk.c" -o "$T/t"; echo "$f:"; "$T/t"; done
