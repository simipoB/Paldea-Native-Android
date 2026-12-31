# The game's culling step run on made-up trees, thread by thread, with any number of threads in a group: t_spv_lanes.py <the game's.spv> <ours.spv> <c1.bin>  (both already inlined: spirv-opt -O)
#   What it leaves (each list's trees, the draw counts, the cleared counters) must be what the game's own shader leaves on groups of 32, the Switch's. The game's on 64 and 128 must be seen to fail.
import sys,struct,random,math
from concurrent.futures import ProcessPoolExecutor
def load(p):
    b=open(p,'rb').read(); w=struct.unpack('<%dI'%(len(b)//4),b); i=5; C={}; T={}; V={}; dec={}; blocks={}; order=[]; cur=None; loops=[]
    while i<len(w):
        n,op=w[i]>>16,w[i]&65535; x=w[i+1:i+n]; i+=n
        if op==71: dec.setdefault(x[0],{})[x[1]]=x[2] if len(x)>2 else 1
        elif op==21: T[x[0]]=('i',x[2])
        elif op==22: T[x[0]]=('f',)
        elif op==20: T[x[0]]=('b',)
        elif op==23: T[x[0]]=('v',x[1],x[2])
        elif op in(28,29): T[x[0]]=('a',x[1])
        elif op==30: T[x[0]]=('t',x[1:])
        elif op==32: T[x[0]]=('p',x[1],x[2])
        elif op==43: C[x[1]]=x[2]
        elif op==46: C[x[1]]=(0,)*4 if T[x[0]][0]=='v' else 0
        elif op in(41,42): C[x[1]]=op==41
        elif op==44: C[x[1]]=tuple(C[y] for y in x[2:])
        elif op==1: C[x[1]]=0
        elif op==59: V[x[1]]=(x[2],T[x[0]][2])
        elif op==54: cur=[]
        elif op==57: raise SystemExit('a call is left: not inlined')
        elif op==248: cur=[]; blocks[x[0]]=cur; order.append(x[0])
        elif cur is not None and op not in(55,246,247,56): cur.append((op,x))
        if op==246: loops.append((order[-1],x[0]))
    at={b:k for k,b in enumerate(order)}
    return dict(C=C,T=T,V=V,dec=dec,blocks=blocks,first=order[0],at=at,loops=[(a,at[a],at[m]) for a,m in loops])
f2=lambda u: struct.unpack('<f',struct.pack('<I',u&0xffffffff))[0]
def u2(f):
    try: return struct.unpack('<I',struct.pack('<f',f))[0]
    except OverflowError: return 0x7f800000 if f>0 else 0xff800000
s32=lambda u: (u&0xffffffff)-((u&0x80000000)<<1); r32=lambda f: f2(u2(f))
def lane(M,mem,bi):   # one thread, all values as 32 bit words (floats too), stopping at what the group does together
    C=dict(M['C']); T=M['T']; V=M['V']; dec=M['dec']; blk=M['first']; prev=None; seen={}
    def flt(o): a=C[o]; return tuple(map(f2,a)) if isinstance(a,tuple) else f2(a)
    while True:
        seen[blk]=seen.get(blk,0)+1; code=M['blocks'][blk]; new={}
        for k,(op,x) in enumerate(code):
            if op!=245: break
            a=[x[j] for j in range(2,len(x),2) if x[j+1]==prev]; new[x[1]]=C[a[0]]
        C.update(new)
        for pc,(op,x) in enumerate(code):
            if op==245: continue
            if op==65:
                b=V.get(x[2]); root,off,t=(x[2],0,b[1]) if b else C[x[2]]
                for y in x[3:]:
                    q=T[t]; c=s32(C[y])
                    if q[0]=='t': off+=0; t=q[1][c]
                    elif q[0]=='a': off+=c*dec[t][6]//4; t=q[1]
                    else: off+=c; t=q[1]
                C[x[1]]=(root,off,t)
            elif op==61:
                r=C.get(x[2]) if x[2] not in V else (x[2],0,V[x[2]][1]); d=dec.get(r[0],{})
                if 11 in d: v=bi[d[11]]; C[x[1]]=v if T[r[2]][0]=='v' else v[r[1]] if isinstance(v,tuple) else v
                else:
                    m=mem[d[33]]; q=T[r[2]]; C[x[1]]=tuple(m[r[1]+j] if r[1]+j<len(m) else 0 for j in range(q[2])) if q[0]=='v' else m[r[1]] if 0<=r[1]<len(m) else 0
            elif op==62: r=C[x[0]]; m=mem[dec[r[0]][33]]; assert 0<=r[1]<len(m),'written outside: %d'%r[1]; m[r[1]]=C[x[1]]
            elif op==234: r=C[x[2]]; m=mem[dec[r[0]][33]]; C[x[1]]=m[r[1]]; m[r[1]]=(m[r[1]]+C[x[5]])&0xffffffff
            elif op==225: pass
            elif op in(339,345):
                key=(sum(seen.get(h,0) for h,a,b in M['loops'] if a<=M['at'][blk]<b),M['at'][blk],pc); C[x[1]]=yield (key,op,C[x[3]] if op==345 else 0,C[x[4]] if op==345 else 0)
            elif op in(124,83): C[x[1]]=C[x[2]]
            elif op==12:
                e=x[3]; a=x[4:]
                if e in(50,): r=u2(f2(C[a[0]])*f2(C[a[1]])+f2(C[a[2]]))
                elif e==31: v=f2(C[a[0]]); r=u2(math.sqrt(v)) if v>=0 else 0x7fc00000
                elif e==3: r=u2(float(math.trunc(f2(C[a[0]]))))
                elif e==4: r=C[a[0]]&0x7fffffff
                elif e in(37,40,79,80): p,q=f2(C[a[0]]),f2(C[a[1]]); r=u2((min if e in(37,79) else max)(p,q))
                elif e==38: r=min(C[a[0]],C[a[1]])
                elif e==41: r=max(C[a[0]],C[a[1]])
                elif e in(39,42): r=(min if e==39 else max)(s32(C[a[0]]),s32(C[a[1]]))&0xffffffff
                elif e in(43,81): r=u2(min(max(f2(C[a[0]]),f2(C[a[1]])),f2(C[a[2]])))
                elif e in(73,75): r=(C[a[0]].bit_length()-1)&0xffffffff
                else: raise SystemExit('ext %d'%e)
                C[x[1]]=r
            elif op==128 or op==130: C[x[1]]=(C[x[2]]+C[x[3]]*(1 if op==128 else -1))&0xffffffff
            elif op==132: C[x[1]]=C[x[2]]*C[x[3]]&0xffffffff
            elif op in(129,131,133,136):
                p,q=f2(C[x[2]]),f2(C[x[3]]); C[x[1]]=u2(p+q if op==129 else p-q if op==131 else p*q if op==133 else p/q if q else math.copysign(math.inf,p) if p else math.nan)
            elif op==127: C[x[1]]=C[x[2]]^0x80000000
            elif op==126: C[x[1]]=-C[x[2]]&0xffffffff
            elif op==111: C[x[1]]=u2(float(s32(C[x[2]])))
            elif op==112: C[x[1]]=u2(float(C[x[2]]))
            elif op==110: v=f2(C[x[2]]); C[x[1]]=max(-2**31,min(2**31-1,int(v)))&0xffffffff if v==v else 0
            elif op==109: C[x[1]]=max(0,min(2**32-1,int(f2(C[x[2]]))))
            elif op==194: C[x[1]]=C[x[2]]>>(C[x[3]]&31)
            elif op==195: C[x[1]]=s32(C[x[2]])>>(C[x[3]]&31)&0xffffffff
            elif op==196: C[x[1]]=C[x[2]]<<(C[x[3]]&31)&0xffffffff
            elif op in(197,198,199): p,q=C[x[2]],C[x[3]]; C[x[1]]=p|q if op==197 else p^q if op==198 else p&q
            elif op==200: C[x[1]]=~C[x[2]]&0xffffffff
            elif op==205: C[x[1]]=bin(C[x[2]]).count('1')
            elif op in(202,203): m=C[x[4]]; C[x[1]]=C[x[2]]>>C[x[3]]&((1<<m)-1)
            elif op==201: m=((1<<C[x[5]])-1)<<C[x[4]]; C[x[1]]=(C[x[2]]&~m|C[x[3]]<<C[x[4]]&m)&0xffffffff
            elif op==169: C[x[1]]=C[x[3]] if C[x[2]] else C[x[4]]
            elif op==168: C[x[1]]=not C[x[2]]
            elif op in(166,167,164,165): p,q=C[x[2]],C[x[3]]; C[x[1]]=p or q if op==166 else p and q if op==167 else p==q if op==164 else p!=q
            elif 170<=op<=179: p,q=C[x[2]],C[x[3]]; p,q=(s32(p),s32(q)) if op in(173,175,177,179) else (p,q); C[x[1]]=[p==q,p!=q,p>q,p>q,p>=q,p>=q,p<q,p<q,p<=q,p<=q][op-170]
            elif 180<=op<=191:
                p,q=f2(C[x[2]]),f2(C[x[3]]); na=p!=p or q!=q; r=[p==q,p!=q,p<q,p>q,p<=q,p>=q][(op-180)//2]; C[x[1]]=(na or r) if op&1 else (not na and r)
            elif op==156: v=f2(C[x[2]]); C[x[1]]=v!=v
            elif op==80: C[x[1]]=tuple(C[y] for y in x[2:])
            elif op==81: C[x[1]]=C[x[2]][x[3]]
            elif op==249: prev,blk=blk,x[0]; break
            elif op==250: prev,blk=blk,x[1] if C[x[0]] else x[2]; break
            elif op==251: prev,blk=blk,next((x[j+1] for j in range(2,len(x),2) if x[j]==C[x[0]]),x[1]); break
            elif op==253: return
            else: raise SystemExit('instruction %d'%op)
def group(M,mem,item,size,rng):   # one dispatch group of 64 threads: groups of `size` threads step in any order; in a group the furthest behind go first, those at one place act together
    G=[]
    for s in range(0,64,size):
        L=[]
        for t in range(s,min(64,s+size)):
            n=t-s; low=lambda c:tuple(((1<<c)-1)>>(32*j)&0xffffffff for j in range(4)); g=lane(M,mem,{26:(item,0,0),27:(t,0,0),41:n,4420:low(n)}); L.append([g,None,n])
        G.append(L)
    live=[]
    for L in G:
        for l in L:
            try: l[1]=next(l[0])
            except StopIteration: l[1]=None
    while any(l[1] for L in G for l in L):
        L=rng.choice([L for L in G if any(l[1] for l in L)]); k=min(l[1][0] for l in L if l[1]); A=[l for l in L if l[1] and l[1][0]==k]; bal=sum(1<<l[2] for l in A); val={l[2]:l[1][2] for l in A}; rq=[(l,l[1]) for l in A]
        for l,(key,op,v,who) in rq:
            r=tuple(bal>>(32*j)&0xffffffff for j in range(4)) if op==339 else val.get(who,0xdeadbeef)
            try: l[1]=l[0].send(r)
            except StopIteration: l[1]=None
def scene(seed,counts,c1):   # kinds of trees with their places, lists and draws, as the shader reads them
    rng=random.Random(seed); s0=[0]*(4+4*len(counts)); s1=[]; s2=[]; s3=[]; s4=[]; s0[0]=len(counts); fw=lambda *a:[u2(float(v)) for v in a]
    for k,n in enumerate(counts):
        nd=rng.randint(1,3); s0[4+4*k:8+4*k]=[k,len(s2)//16,len(s4)//8,len(s3)]
        r=[0]*32; r[1]=0; r[2]=n; r[3]=nd; r[4]=rng.randint(0,3); r[5]=u2(1e9); r[6]=r[5]; r[7]=u2(1e9); r[8:12]=fw(0,1,0,1.5); r[12:16]=fw(0,0,0,0); r[29]=0; r[30]=rng.randint(0,3); r[31]=9; s1+=r
        for j in range(n): x,z=rng.uniform(-60,60),rng.uniform(-60,60); s2+=fw(1,0,0,0,0,1,0,0,0,0,1,0,x,0,z,1)
        for d in range(2*nd): s4+=[36,777,0,0,777,rng.randint(0,2),0,0]
        s3+=[0xffffffff]*(6*n+(-6*n)%4)
    pl=[0]*(4*4096); pl[4*28:4*34]=fw(1,0,0,20, 0,0,1,30, -1,0,0,35, 0,0,0,1, 0,0,0,1, 0,0,0,1); pl[4*19:4*20]=fw(3,0,2,0); z=[0]*(4*4096)
    return {1:list(z),2:c1+[0]*(4*4096-len(c1)),8:pl,9:list(z),10:list(z),3:s0,4:s1,5:s2,6:s3,7:s4}
def run(a):
    M,sizes,seed,counts,c1,times=a; out=[]
    for size in sizes:
        rng=random.Random(seed*7+size); mem=scene(seed,counts,c1); res=[]
        for t in range(times):   # (frames in a row: what one leaves behind the next finds)
            mem[6]=[0xffffffff]*len(mem[6]); o=list(range(len(counts))); rng.shuffle(o)
            for it in o: group(M,mem,it,size,rng)
            s0=mem[3]; L=[]
            for k,n in enumerate(counts):
                b=s0[7+4*k]; nx=s0[11+4*k] if k+1<len(counts) else len(mem[6]); L.append(tuple(tuple(sorted(mem[6][b+j*n:min(nx,b+j*n+n)])) for j in range(6)))
            res.append((L,list(mem[4]),list(mem[7])))
        out.append(res)
    return out
if __name__=='__main__':
    A,B=load(sys.argv[1]),load(sys.argv[2]); c=open(sys.argv[3],'rb').read(); c1=list(struct.unpack('<%dI'%(len(c)//4),c)); bad=0
    J=[(s,cn) for s,cn in ((1,[1,5,32]),(2,[33,20]),(3,[64,63]),(4,[100]),(5,[150,7]),(6,[65,31,2]))]
    with ProcessPoolExecutor(6) as X:
        old=[X.submit(run,(A,(32,16,64,128),s,cn,c1,2)) for s,cn in J]; new=[X.submit(run,(B,(8,16,32,64,128),s,cn,c1,2)) for s,cn in J]; hit={64:0,128:0}; drawn=0
        for (s,cn),o,w in zip(J,old,new):
            t,o16,o64,o128=o.result(); vis=sum(1 for L in t[1][0] for l in L for v in l if v!=0xffffffff); drawn+=vis; clean=all(v==0 for k in range(len(cn)) for v in t[1][1][32*k:32*k+1]+t[1][1][32*k+16:32*k+21])
            if not clean: print('  the scene leaves counters:',cn); bad=1
            if o16!=t: print('  ✗ the game\'s on 16 is not its own on 32:',cn); bad=1
            hit[64]+=o64!=t; hit[128]+=o128!=t
            for z,r in zip((8,16,32,64,128),w.result()):
                if r!=t: print('  ✗ ours on groups of %d, trees %s'%(z,cn)); bad=1
            print('  trees of each kind %s: %d places in the lists; the game\'s on groups of 64: %s, 128: %s'%(cn,vis,'wrong' if o64!=t else 'right','wrong' if o128!=t else 'right'))
    if not drawn or not hit[64] or not hit[128]: print('✗ the fault does not show in the game\'s own shader: the check checks nothing'); bad=1
    print('ours leaves what the Switch leaves, on groups of 8 to 128 threads' if not bad else '✗ not the same'); sys.exit(bad)
