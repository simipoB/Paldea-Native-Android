#!/bin/bash
# t_px_exact.c on lavapipe, through the native renderer alone and through the game renderer.   bash t_px_exact.sh    (after `bash build.sh GAME=${GAME:-01008F6008C5E000} native gr` in dm/pc)
set -u; GAME=${GAME:-01008F6008C5E000}; cd "$(dirname "$0")/../../pc" || exit 1; O=out/pc-$GAME; W=$(mktemp -d); trap 'rm -rf "$W"' EXIT; mkdir -p "$W/in"
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}
G=${GLSLC:-$(command -v glslc || ls ${NDK:-$HOME/android-ndk}/shader-tools/linux-x86_64/glslc)} || exit 1
cp ../gfx/golden/synth/flat.vert "$W/"
printf '#version 450\nlayout(location = 0) out vec4 o;\nvoid main() { ivec2 p = ivec2(gl_FragCoord.xy); o = vec4(float(p.x & 255), float(p.y & 255), float(p.x >> 8 | p.y >> 8 << 4), 255.0) / 255.0; }\n' > "$W/px_put.frag"
# the scale helpers as the translator writes them (HelperFunctionManager.cs TexelFetchScale, TextureSizeUnscale); the two ways to find one's own pixel
for v in place size; do cat > "$W/px_$v.frag" <<E
#version 450
layout(location = 0) in vec3 uv; layout(location = 0) out vec4 o;
layout(set = 0, binding = 0, std140) uniform SUP { uvec4 head[12]; vec4 render_scale[73]; } support_buffer;
layout(set = 0, binding = 1) uniform sampler2D fp_t0; layout(set = 0, binding = 2) uniform sampler2D fp_t1;
int at(int v, int k, int y) { float s = support_buffer.render_scale[1 + k].x; if (s == 1.0) return v; if (s < 0.0) return int(float(v) * -s + mod(y != 0 ? gl_FragCoord.y : gl_FragCoord.x, -s)); return int(float(v) * s); }
int un(int v, int k) { float s = abs(support_buffer.render_scale[1 + k].x); return s == 1.0 ? v : int(float(v) / s); }
ivec2 place(vec4 t) { ivec3 v = ivec3(t.xyz * 255.0 + 0.5); return ivec2(v.x + (v.z & 15) * 256, v.y + (v.z >> 4) * 256); }
void main() {
    ivec2 me = ivec2(gl_FragCoord.xy), size = ivec2(un(textureSize(fp_t0, 0).x, 0), un(textureSize(fp_t0, 0).y, 0));
    vec2 g = $([ $v = place ] && echo 'vec2(gl_FragCoord.x / support_buffer.render_scale[0].x, gl_FragCoord.y / support_buffer.render_scale[0].x)' || echo 'vec2(size) * uv.xy'); ivec2 p = ivec2(int(trunc(g.x)), int(trunc(g.y))), h = p >> 1;
    ivec2 a = place(texelFetch(fp_t0, ivec2(at(p.x, 0, 0), at(p.y, 0, 1)), 0)), b = place(texelFetch(fp_t1, ivec2(at(h.x, 1, 0), at(h.y, 1, 1)), 0));
    o = vec4(a == me ? 0.0 : 0.5, size == ivec2(1920, 1080) ? 0.0 : 0.5, b == me >> 1 ? 0.0 : 0.5, 1.0); }
E
done
for s in flat.vert px_put.frag px_place.frag px_size.frag; do $G --target-env=vulkan1.0 -o "$W/in/$s.spv" "$W/$s" || exit 1; done
GD=$(python3 ../games/game.py dirs $GAME | tr ' ' '\n' | sed 's/^/-I/' | tr '\n' ' '); r=0; export SYNTH=${SYNTH_OUT:-$W/in}; [ -n "${SYNTH_OUT:-}" ] && mkdir -p "$SYNTH_OUT" && cp "$W"/in/* "$SYNTH_OUT/"
for t in native gr; do
    [ $t = gr ] && L="$(ls $O/grobj/*.o) $(ls $O/nobj/*.o | grep -v nr_shim)" || L=$(ls $O/nobj/*.o)
    ${CC:-gcc} -O1 -g -fPIC -w -include compat/pc_compat.h -Icompat -Iout/vkinc -I../gfx/nvn -I../gfx/nvn/include -I$O/gen $GD -I../gfx/native -I../gfx/golden ../gfx/tests/t_px_exact.c -o "$W/t" $L $(ls $O/obj/*.o | grep -v 'golden\|nvn_vk.o') -lz -lm -ldl -lpthread -lstdc++ -Wl,-z,muldefs || exit 1
    [ -n "${BIN:-}" ] && cp "$W/t" "$BIN-$t"   # (BIN=<path>, SYNTH_OUT=<folder>: the two programs and their shaders kept, for simdev/run_simdev.sh)
    for e in ${CASES:-0.7 0.75 0.6 0.5 0.85 0.65 1}; do export DM_NR_RES_SCALE=$e   # (the old reads first: what they had wrong by the size is what the new ones may not pass)
        echo "== $t, 3D at $e, DM_NR_PIXEL_EXACT=0"; x=; [ $e = 0.7 ] && x=T_SEE=1; env DM_NR_PIXEL_EXACT=0 $x timeout ${T:-60} "$W/t" "$W/sh" > "$W/old" 2> "$W/log" || { r=1; echo "failed"; }; cat "$W/old"; old=$(sed -n 's/.*by the size times.*: \([0-9.]*\) % read another.*/\1/p' "$W/old")
        echo "== $t, 3D at $e"; T_OLD=${old:-0} timeout ${T:-60} "$W/t" "$W/sh" 2> "$W/log" || { r=1; echo "failed"; }; grep "RED\|full-screen steps" "$W/log" | head -5; done; done
exit $r
