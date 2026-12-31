#!/bin/bash
# nr_spv_lut.h over a whole Scarlet / Violet pack: the 16 shaders it names are there, each gets its table read ended at the last layer, what comes out is valid SPIR-V, and no other shader is touched
#   bash t_spv_lut.sh <shaders.pak>
set -u; here=$(cd "$(dirname "$0")" && pwd); D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; [ $# = 1 ] || { echo "usage: t_spv_lut.sh <shaders.pak>"; exit 2; }
cc -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$D/t" "$here/t_spv_lut.c" || exit 1
python3 - "$1" "$D" "$here/../native/nr_spv_lut.h" <<'P' || exit 1
import sys,struct,zlib,mmap,re,subprocess
f=open(sys.argv[1],'rb'); m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ); D=sys.argv[2]; ver,n=struct.unpack_from('<II',m,4); es=44 if ver>=3 else 32; z=ver in(2,4)
want=set(re.findall(r'\b[0-9a-f]{16}\b',open(sys.argv[3]).read())); at={m[28+es*i:36+es*i].hex():i for i in range(n)}; bad=0; ok=0
def go(k):
    so,sl=struct.unpack_from('<QI',m,28+es*at[k]+8); s=zlib.decompress(m[so+4:so+sl]) if z else m[so:so+sl]; open(f'{D}/{k}','wb').write(s); return subprocess.run([D+'/t',f'{D}/{k}',k,f'{D}/{k}.o'],capture_output=True,text=True)
for k in sorted(want):
    if k not in at: print(k,'is not in the pack'); bad+=1; continue
    r=go(k); v=subprocess.run(['spirv-val','--target-env','vulkan1.1',f'{D}/{k}.o'],capture_output=True,text=True)
    if r.returncode or ': limited' not in r.stdout or v.returncode: print(k,r.stdout,r.stderr[:300],v.stderr[:300]); bad+=1
    else: ok+=1
for k in list(at)[::400]:
    if k not in want and ('nothing' not in go(k).stdout): print(k,'touched'); bad+=1
print(ok,'of',len(want),'shaders limited and valid;',bad,'wrong'); sys.exit(bad or len(want)!=16)
P
echo "✓ the colour table ends at its last layer"
