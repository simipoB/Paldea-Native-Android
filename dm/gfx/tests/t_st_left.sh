#!/bin/bash
# t_st_left.c on lavapipe, through the native renderer alone and through the game renderer.   bash t_st_left.sh    (after `bash build.sh GAME=${GAME:-01008F6008C5E000} native gr` in dm/pc)
set -u; GAME=${GAME:-01008F6008C5E000}; cd "$(dirname "$0")/../../pc" || exit 1; O=out/pc-$GAME; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; mkdir -p "$W/in"
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}
G=${GLSLC:-$(command -v glslc || ls ${NDK:-$HOME/android-ndk}/shader-tools/linux-x86_64/glslc)} || exit 1
cp ../gfx/golden/synth/flat.vert ../gfx/golden/synth/flat.frag ../gfx/golden/synth/lit.vert "$W/"
printf '#version 450\nlayout(location = 0) in vec3 uv; layout(location = 0) out vec4 o;\nlayout(set = 0, binding = 0) uniform sampler2D fp_t0;\nvoid main() { o = texture(fp_t0, uv.xy); }\n' > "$W/st_smp.frag"
for s in flat.vert flat.frag lit.vert st_smp.frag; do $G --target-env=vulkan1.0 -o "$W/in/$s.spv" "$W/$s" || exit 1; done
GD=$(python3 ../games/game.py dirs $GAME | tr ' ' '\n' | sed 's/^/-I/' | tr '\n' ' '); r=0; export SYNTH=${SYNTH_OUT:-$W/in}; [ -n "${SYNTH_OUT:-}" ] && mkdir -p "$SYNTH_OUT" && cp "$W"/in/* "$SYNTH_OUT/"
for t in native gr; do
    [ $t = gr ] && L="$(ls $O/grobj/*.o) $(ls $O/nobj/*.o | grep -v nr_shim)" || L=$(ls $O/nobj/*.o)
    ${CC:-gcc} -O1 -g -fPIC -w -include compat/pc_compat.h -Icompat -Iout/vkinc -I../gfx/nvn -I../gfx/nvn/include -I$O/gen $GD -I../gfx/native -I../gfx/golden ../gfx/tests/t_st_left.c -o "$W/t" $L $(ls $O/obj/*.o | grep -v 'golden\|nvn_vk.o') -lz -lm -ldl -lpthread -lstdc++ -Wl,-z,muldefs || exit 1
    [ -n "${BIN:-}" ] && cp "$W/t" "$BIN-$t"   # (BIN=<path>, SYNTH_OUT=<folder>: the two programs and their shaders kept, for simdev/run_simdev.sh)
    for e in A=1 DM_NR_RENDERPASS=1 "DM_NR_RENDERPASS=1 DM_NR_RES_SCALE=0.7" DM_NR_RES_SCALE=0.7 "DM_NR_RES_SCALE=0.7 DM_NR_SGSR=1" ${OLD-"DM_NR_ST_PLACE=1,T_WANT=0,1,0" "DM_NR_ST_QUIET=0,DM_NR_ST_PLACE=1,T_WANT=0,1,1" "DM_NR_RES_SCALE=0.7,DM_NR_SGSR_READ=0,T_WANT=1,0,0"}; do
        x=$(echo "$e" | sed 's/,\([A-Z]\)/ \1/g'); echo "== $t, $x"; env $x timeout ${T:-60} "$W/t" "$W/sh" 2> "$W/log" || { r=1; echo "failed"; }; grep "RED\|stores left out: only\|stores left out: learnt" "$W/log" | head -4; done; done
exit $r
