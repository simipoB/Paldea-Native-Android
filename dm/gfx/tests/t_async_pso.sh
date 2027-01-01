#!/bin/bash
# t_async_pso.c on lavapipe: how many workers make the missing pipelines.   bash t_async_pso.sh    (after `bash build.sh GAME=$GAME gr` in dm/pc)   SAN="-fsanitize=thread"
set -u; export GAME=${GAME:-01008F6008C5E000}; cd "$(dirname "$0")/../../pc" || exit 1; O=out/pc-$GAME; W=$(mktemp -d); export DM_PROGRAM_ID=$GAME
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}
GD=$(python3 ../games/game.py dirs $GAME | tr ' ' '\n' | sed 's/^/-I/' | tr '\n' ' ')
gcc -O1 -g -fPIC -w ${SAN:-} -include compat/pc_compat.h -Icompat -Iout/vkinc -I../gfx/nvn -I../gfx/nvn/include -I$O/gen $GD -I../gfx/native -I../gfx/golden ../gfx/tests/t_async_pso.c -o "$W/t" \
    $O/grobj/*.o $(ls $O/nobj/*.o | grep -v 'nr_shim\|nr_shader.o') $(ls $O/obj/*.o | grep -v 'golden\|gr_frames\|nvn_vk.o') -lz -lm -ldl -lpthread -lstdc++ -Wl,-z,muldefs || exit 1
r=0; run() { n=$1; shift; echo "-- ${*:-the default}: $n at once"; env "$@" DM_VK_PCACHE=$W/pcache.bin timeout 60 "$W/t" $n 2> "$W/log" || r=1
  grep "missing ones" "$W/log" || r=1; grep -c "missing ones" "$W/log" | grep -qx 1 || { echo "FAIL: not one log line"; r=1; }; grep "\[RED\]\|WARNING: Thread\|ERROR: Addr" "$W/log" | sort | uniq -c | head -5; }
run 2 DM_VK_PIPE_KEEP=0; run 1 DM_VK_PIPE_KEEP=800; run 1 DM_VK_PIPE_KEEP=0 DM_NR_ASYNC_THREADS=1; run 3 DM_VK_PIPE_KEEP=0 DM_NR_ASYNC_THREADS=3; rm -rf "$W"; exit $r
