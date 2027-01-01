#!/bin/bash
# Alpha to coverage with one sample as a dropped pixel (nr_shader.c a2c_kill, nr_spv_alpha.h) over pixel shaders taken from a pack: valid SPIR-V, the right pixels dropped, the rest bit for bit the same;
#   then the check itself is checked: with the compare turned round it must see it.
#   bash t_a2c_kill.sh <folder of <key>.s modules>     env: JOBS=8 LANES=512
set -u; here=$(cd "$(dirname "$0")" && pwd); D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; [ $# = 1 ] || { echo "usage: t_a2c_kill.sh <folder>"; exit 2; }
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$D/t" "$here/t_a2c_kill.c" || exit 1
n=0; no=0; for f in "$1"/*.s; do k=$(basename "$f" .s); if "$D/t" "$f" "$D/$k.o" > "$D/log" 2>&1; then echo "$f $D/$k.o $k -1 -" >> "$D/in"; n=$((n+1)); else no=$((no+1)); echo "$k: $(head -c 200 "$D/log")"; fi; done
bad=$(ls "$D"/*.o | xargs -P 8 -I{} sh -c 'spirv-val --target-env vulkan1.3 {} >/dev/null 2>&1 || echo {}' | wc -l); was=$(cut -d" " -f1 "$D/in" | xargs -P 8 -I{} sh -c 'spirv-val --target-env vulkan1.3 {} >/dev/null 2>&1 || echo {}' | wc -l)
echo "$n rewritten, $no not; invalid $was before, $bad after"; [ "$bad" -le "$was" ] || exit 1
PYTHONPATH="$here" python3 "$here/t_a2c_kill.py" "$D/in" || exit 1
python3 - "$D" <<'P'
import struct,sys
D=sys.argv[1]; L=open(D+'/in').read().splitlines()[::12]; o=open(D+'/ctl','w')
for l in L:
    a,b,*r=l.split(); w=list(struct.unpack('<%dI'%(len(open(b,'rb').read())//4),open(b,'rb').read())); i=5; at=0
    while i<len(w):
        if w[i]&65535==190: at=i
        i+=w[i]>>16
    w[at]=(w[at]&0xffff0000)|184; open(b+'.e','wb').write(struct.pack('<%dI'%len(w),*w)); o.write(' '.join([a,b+'.e']+r)+'\n')
P
echo "the check itself, the compare turned round:"; PYTHONPATH="$here" python3 "$here/t_a2c_kill.py" "$D/ctl" | head -1 | grep -q "'right'" && { echo "✗ not seen"; exit 1; }
echo "✓ faded pixels are dropped by the shader"
