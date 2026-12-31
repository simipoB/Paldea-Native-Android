#!/bin/bash
# nr_spv_lanes.h, the culling step of Scarlet / Violet (trees and fences that flash): rewritten from a pack, valid SPIR-V, then run beside the game's own on made-up trees with groups of
# 8 to 128 threads (t_spv_lanes.py says what is checked). Other shaders with a ballot in the pack are rewritten and validated too.
#   bash t_spv_lanes.sh <shaders.pak>      SPIRV_OPT: spirv-opt (the NDK has one)
set -u; here=$(cd "$(dirname "$0")" && pwd); D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; [ $# = 1 ] || { echo "usage: t_spv_lanes.sh <shaders.pak>"; exit 2; }
command -v spirv-val >/dev/null || { echo "✗ no spirv-val"; exit 1; }
O=${SPIRV_OPT:-$(command -v spirv-opt || ls "${NDK:-/nonexistent}"/shader-tools/*/spirv-opt "$HOME"/tc1219/android-ndk-*/shader-tools/*/spirv-opt 2>/dev/null | head -1)}; [ -x "$O" ] || { echo "✗ no spirv-opt"; exit 1; }
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$D/t" "$here/t_spv_lanes.c" || exit 1
python3 - "$1" "$D" <<'P' || exit 1
import struct,sys,zlib,mmap
F=open(sys.argv[1],'rb'); m=mmap.mmap(F.fileno(),0,access=mmap.ACCESS_READ); D=sys.argv[2]; ver,n=struct.unpack_from('<II',m,4); es=44 if ver>=3 else 32; z=ver in(2,4); got=0; NB=struct.pack('<I',4<<16|0)
for i in range(n):
    e=28+es*i; k=m[e:e+8].hex(); so,sl,ro,rl=struct.unpack_from('<QIQI',m,e+8)
    b=zlib.decompressobj().decompress(m[so+4:so+sl],1024) if z else m[so:so+1024]; w=struct.unpack('<%dI'%(len(b)//4),b[:len(b)//4*4]); j=5; cs=0
    while j<len(w) and w[j]>>16:
        if w[j]&65535==15: cs=w[j+1]==5; break
        j+=w[j]>>16
    if not cs: continue
    b=zlib.decompress(m[so+4:so+sl]) if z else m[so:so+sl]; w=struct.unpack('<%dI'%(len(b)//4),b); j=5; bal=0
    while j<len(w): bal|=w[j]&65535==339; j+=w[j]>>16
    if not bal: continue
    got+=1; open(f'{D}/{k}.spv','wb').write(b); r=m[ro:ro+rl]; r=zlib.decompress(r[4:]) if z else r; c=[l[3:] for l in r.decode().split('\n') if l.startswith('c1 ')]; open(f'{D}/{k}.c1','wb').write(bytes.fromhex(c[0]) if c else b'')
print(got,'compute shaders with a ballot'); sys.exit(not got)
P
bad=0; for f in "$D"/????????????????.spv; do g=${f%.spv}.new; "$D/t" "$f" "$g" && spirv-val --target-env vulkan1.1 "$g" || { echo "✗ $(basename "$f")"; bad=1; }; done
k=eb4efa2c0ba49f2e; if [ -f "$D/$k.new" ]; then "$O" -O "$D/$k.spv" -o "$D/a.spv" && "$O" -O "$D/$k.new" -o "$D/b.spv" && python3 "$here/t_spv_lanes.py" "$D/a.spv" "$D/b.spv" "$D/$k.c1" || bad=1; fi
[ $bad = 0 ] && echo "all right"; exit $bad
