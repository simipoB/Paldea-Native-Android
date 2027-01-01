#!/bin/bash
# t_bind_cache.c on lavapipe.   bash t_bind_cache.sh    (after `bash build.sh GAME=${GAME:-01008F6008C5E000} gr` in dm/pc)   NR_TEX=<another nr_tex.c>: the test on that one
set -u; GAME=${GAME:-01008F6008C5E000}; cd "$(dirname "$0")/../../pc" || exit 1; O=out/pc-$GAME; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}; F=${NR_TEX:-$PWD/../gfx/native/nr_tex.c}; C=; grep -q '^static bind_cache \*bind_cache_get(' "$F" && C=-DCACHE
GD=$(python3 ../games/game.py dirs $GAME | tr ' ' '\n' | sed 's/^/-I/' | tr '\n' ' ')
build() { gcc -g -fPIC -w "$@" $C "-DNR_TEX=\"$F\"" -include compat/pc_compat.h -Icompat -Iout/vkinc -I../gfx/nvn -I../gfx/nvn/include -I$O/gen $GD -I../gfx/native -I../gfx/golden ../gfx/tests/t_bind_cache.c \
    $O/grobj/*.o $(ls $O/nobj/*.o | grep -v 'nr_shim\|nr_tex.o') $(ls $O/obj/*.o | grep -v 'golden\|gr_frames\|nvn_vk.o') -lz -lm -ldl -lpthread -lstdc++; }
build -O2 -o "$W/t" || exit 1; build -O1 -fsanitize=address -o "$W/a" || exit 1; build -O1 -fsanitize=thread -o "$W/s" || exit 1
run() { local p=$1; shift; timeout ${T:-80} "$p" "$@" 2> "$W/log"; local r=$?; grep -h "RED\|Sanitizer\|    #[0-4] " "$W/log" | head -${LOG:-12} | cut -c1-200; [ $r = 0 ] || { echo "FAIL $* (exit $r)"; bad=1; }; }; bad=0
run "$W/t" known; export ASAN_OPTIONS=detect_leaks=0:handle_segv=0:allow_user_segv_handler=1 TSAN_OPTIONS="suppressions=$W/supp"
printf 'race:libvulkan_lvp\ncalled_from_lib:libvulkan_lvp.so\ncalled_from_lib:libvulkan.so\n' > "$W/supp"
run "$W/a" known; run "$W/t" random; run "$W/a" random 15000; [ -n "$C" ] && DM_NR_VIEW_CACHE=check run "$W/t" random; run "$W/t" threads 2; run setarch -R "$W/s" threads 4
run "$W/t" speed; [ -n "$C" ] && { echo "     DM_NR_VIEW_CACHE=0:"; export DM_NR_VIEW_CACHE=0; run "$W/t" known | tail -1; run "$W/t" speed; }
exit $bad
