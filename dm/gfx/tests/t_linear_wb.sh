#!/bin/bash
# t_linear_wb.c on lavapipe, through the native renderer alone and through the game renderer.   bash t_linear_wb.sh    (after `bash build.sh GAME=${GAME:-01008F6008C5E000} native gr` in dm/pc)
set -u; GAME=${GAME:-01008F6008C5E000}; cd "$(dirname "$0")/../../pc" || exit 1; O=out/pc-$GAME; W=$(mktemp -d); mkdir -p $O/synth; trap 'rm -rf "$W"' EXIT
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}
G=${GLSLC:-$(command -v glslc || ls ${NDK:-$HOME/android-ndk}/shader-tools/linux-x86_64/glslc)} || exit 1; for s in ../gfx/golden/synth/{flat,lit}.{vert,frag}; do $G --target-env=vulkan1.0 -o $O/synth/$(basename $s).spv $s || exit 1; done
GD=$(python3 ../games/game.py dirs $GAME | tr ' ' '\n' | sed 's/^/-I/' | tr '\n' ' '); r=0; export SYNTH=$PWD/$O/synth
for t in native gr; do
    [ $t = gr ] && L="$(ls $O/grobj/*.o) $(ls $O/nobj/*.o | grep -v nr_shim)" || L=$(ls $O/nobj/*.o)
    ${CC:-gcc} -O1 -g -fPIC -w -include compat/pc_compat.h -Icompat -Iout/vkinc -I../gfx/nvn -I../gfx/nvn/include -I$O/gen $GD -I../gfx/native -I../gfx/golden ../gfx/tests/t_linear_wb.c -o "$W/t" $L $(ls $O/obj/*.o | grep -v 'golden\|nvn_vk.o') -lz -lm -ldl -lpthread -lstdc++ -Wl,-z,muldefs || exit 1
    [ -n "${BIN:-}" ] && cp "$W/t" "$BIN-$t"   # (BIN=<path>: the two programs kept, for simdev/run_simdev.sh)
    for e in A=1 DM_VK_NO_LINEAR_WB=1 DM_NR_RES_SCALE=0.7 T_DRIVER=18 "T_DRIVER=18 DM_VK_LINEAR_WB_STAGED=0"; do echo "== $t, $e"; env $e timeout ${T:-60} "$W/t" "$W/sh" 2> "$W/log" || { r=1; echo "failed"; }; grep "RED\|linear texture" "$W/log" | head -5; done; done
exit $r
