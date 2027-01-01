# t_a2c_kill.py <list: "before.spv after.spv name c1bind c1hex">: what comes out drops exactly the pixels the shader dropped and those whose alpha at location 0 is not at least half, and leaves every output of the others bit for bit
import os,sys,struct
A=list(sys.argv); sys.argv=[A[0],A[1],os.environ.get('LANES','512')]
import numpy as np, spvrun as R
from concurrent.futures import ProcessPoolExecutor
def half(b):   # the reference (a specialization constant) given its value, as the pipeline does
    w=list(struct.unpack('<%dI'%(os.path.getsize(b)//4),open(b,'rb').read())); i=5
    while i<len(w):
        if w[i]&65535==50: w[i]=(w[i]&0xffff0000)|43; w[i+3]=0x3f000000
        i+=w[i]>>16
    open(b+'.h','wb').write(struct.pack('<%dI'%len(w),*w)); return b+'.h'
def one(l):
    a,b,nm,cb,hx=l.split(); b=half(b)
    try: (p,_),(q,_)=R.run(a,int(cb),b'',0,R.whole(a)),R.run(b,int(cb),b'',0,R.whole(b))
    except R.Skip as e: return nm,'skipped: %s'%e,0,0,0
    al=p[(0,0,-1)][3]; want=p['kill'][0]|~(al>=0.5); ok=~want; bad=want!=q['kill'][0]
    if p.keys()!=q.keys(): return nm,'outputs',0,0,0
    for k in p:
        if k=='kill': continue
        for u,v in zip(p[k],q[k]): bad|=ok&(R.bits(u)!=R.bits(v))
    return nm,'wrong' if bad.any() else 'right',int(p['kill'][0].sum()),int(want.sum()),len(want)
if __name__=='__main__':
    import collections
    with ProcessPoolExecutor(int(os.environ.get('JOBS','8'))) as x: r=list(x.map(one,open(A[1]).read().splitlines(),chunksize=2))
    c=collections.Counter(k[1] for k in r); print(dict(c)); g=[k for k in r if k[1]=='right']
    print('dropped by the shader itself %.1f %%, with the alpha %.1f %%; shaders where the alpha drops some: %d'%(100*sum(k[2] for k in g)/max(1,sum(k[4] for k in g)),100*sum(k[3] for k in g)/max(1,sum(k[4] for k in g)),sum(k[3]>k[2] for k in g)))
    [print(k) for k in r if k[1] not in('right',)][:10]; sys.exit(c.get('wrong',0)+c.get('outputs',0)>0 or not g)
