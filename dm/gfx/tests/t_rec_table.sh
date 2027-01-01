#!/bin/bash
# The recording table (which list an NVN command buffer records into: every record of every recording thread asks) with threads: the real lookup is cut out of gr/gr_rec.c.   bash t_rec_table.sh
set -e; cd "$(dirname "$0")"; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT; S=${SRC:-../gr/gr_rec.c}
{ awk '/^enum \{ CBN = / { on = 1 } on { print } on && /^static gr_list \*cb_list\(/ { last = 1 } last && /^}/ { exit }' $S; sed -n '/^static void cb_set(const void \*cb, gr_list \*nl) {/,/^}/p' $S; } > $O/table.inc
grep -q '^static gr_list \*cb_list(' $O/table.inc && grep -q '^static void cb_set(' $O/table.inc || { echo "gr_rec.c: the piece was not found"; exit 1; }
${CC:-cc} -O2 -g -Wall -Wno-unused-function -Wno-misleading-indentation -I$O -o $O/t t_rec_table.c -lpthread; $O/t
DM_GR_REC_LOCK=1 $O/t   # (with the lock for each lookup, as before 12-31)
# the same under ThreadSanitizer (its memory map needs a fixed layout)
if ${CC:-cc} -O1 -g -fsanitize=thread -Wno-unused-function -I$O -o $O/ts t_rec_table.c -lpthread 2>/dev/null; then QUICK=1 setarch -R $O/ts 2>$O/tsan.log && ! grep -q "WARNING: ThreadSanitizer" $O/tsan.log && echo "ok   ThreadSanitizer: nothing" || { head -40 $O/tsan.log; echo "FAIL ThreadSanitizer"; exit 1; }
else echo "(no ThreadSanitizer here)"; fi
