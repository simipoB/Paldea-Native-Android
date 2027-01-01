# Runs two SPIR-V fragment modules (before, after) over many made-up pixels and compares every output bit for bit (NaN = NaN, -0 = 0).
#   spvrun.py <list: "before.spv after.spv name c1bind c1hex"> [lanes] [ftz]
# Every pixel has its own uniforms, inputs and textures, special values among them (0, -0, huge, tiny; NaN and infinity from the vertex stage and textures). Where SPIR-V leaves
# a result to the driver (NMin of a NaN as Arm's driver did it, log2 (0), sqrt (-1), a float too big for an int), a made-up wrong number comes back: a test that was needed and is gone shows.
import os,sys,struct,numpy as np,zlib,re
from concurrent.futures import ProcessPoolExecutor
np.seterr(all='ignore'); F=np.float32; U=np.uint32; I=np.int32
LN=int(sys.argv[2]) if len(sys.argv)>2 else 1024; FTZ=len(sys.argv)>3 and sys.argv[3]=='ftz'
SPU=np.array([0,-0.0,1,-1,.5,1e9,-1e9,1e-9,1e-38,2,-.5,1000],F); SPI=np.array([0,-0.0,1,-1,np.nan,np.inf,-np.inf,1e30,-1e30,1e-38,.5,-.5],F)
def mix(h):
    h=h.astype(np.uint64); h=(h^(h>>np.uint64(16)))*np.uint64(0x45d9f3b)&np.uint64(0xffffffff); h=(h^(h>>np.uint64(16)))*np.uint64(0x45d9f3b)&np.uint64(0xffffffff); return (h^(h>>np.uint64(16))).astype(U)
LANE=mix(np.arange(LN,dtype=U)+U(77))
def rnd(h,sp,rate=16):   # numbers from a hash: mostly ordinary, one in `rate` special
    k=mix(h^U(0x1234567)); v=(h.astype(np.float64)/2**32*2-1); e=k%U(5); s=np.array([1,1,4,100,.05])[e]; v=(v*s).astype(F); q=k>>U(8); pick=(LANE&U(3))==0
    return np.where(pick&(q%U(rate)==0),sp[(q>>U(8))%U(len(sp))],v).astype(F)
def bits(x): x=np.where(x==0,F(0),x).astype(F) if x.dtype==F else x; b=x.view(U) if x.dtype!=bool else x.astype(U); return np.where(np.isnan(x),U(0x7fc00000),b) if x.dtype==F else b
def fl(x):
    x=x.astype(F)
    return np.where(np.abs(x)<F(1.17549435e-38),F(0),x) if FTZ else x
GARB=F(12345.678)
class Skip(Exception): pass
SCALE=not os.environ.get('ANYSCALE')
def whole(path):
    """The render scales that are 1 in every frame: the shadow maps' (2D arrays at registers 28 and 38: only a plain 2D target is ever drawn smaller, nr_tex.c res_eligible). Their
    places worked out as nr_shader.c does it (textures by binding, arrays of bindings left out), apart from the pass being tested. Returns the buffer's binding and byte offsets"""
    d=open(path,'rb').read(); w=struct.unpack('<%dI'%(len(d)//4),d); i=5; nm={}; bd={}; img={}; pt={}; tx=[]; sup=None
    while i<len(w) and w[i]&65535!=54:
        n,op=w[i]>>16,w[i]&65535; x=w[i:i+n]; i+=n
        if op==5: nm[x[1]]=struct.pack('<%dI'%(n-2),*x[2:]).split(b'\0')[0].decode('latin1')
        elif op==71 and x[2]==33: bd[x[1]]=x[3]
        elif op==25: img[x[1]]=(x[7]==1,x[3]==1 and x[5]==1)
        elif op==27: img[x[1]]=img[x[2]]
        elif op==32 and x[3] in img: pt[x[1]]=img[x[3]]
        elif op==59 and x[1] in pt and pt[x[1]][0]: tx.append((bd[x[2]],pt[x[1]][1] and nm.get(x[2]) in('fp_t_tcb_28','fp_t_tcb_38')))
        elif op==59 and x[3]==2 and nm.get(x[2])=='support_buffer': sup=bd[x[2]]
    return sup,[192+16*(1+j) for j,(b,y) in enumerate(sorted(tx)) if y]
def run(path,c1b,c1,why,one_at=(None,[])):
    d=open(path,'rb').read(); w=struct.unpack('<%dI'%(len(d)//4),d); ty={}; V={}; dec={}; ptr={}; mem={}; i=5; blocks=[]; cur=None; infn=0; fns={}; entry=0; alen={}; loc={}; bi={}; T={}
    full=lambda v,dt: np.full(LN,v,dt)
    def zero(t):
        k=ty[t]
        return [full(0,k[1])] if k[0]=='s' else [full(0,ty[k[1]][1])]*k[2] if k[0]=='v' else [full(0,ty[k[1]][1])]*alen[t] if k[0]=='a' and t in alen and ty[k[1]][0]=='s' else None
    outs={}
    code=[]
    while i<len(w):
        n,op=w[i]>>16,w[i]&65535; x=w[i:i+n]; i+=n
        if op==15: entry=x[2]
        if op==54: code=fns[x[2]]=([],[]); infn=1; continue
        if infn:
            code[0].append(x[2]) if op==55 else code[1].append(x)
            continue
        if op==71: dec.setdefault(x[1],{})[x[2]]=x[3] if n>3 else 1
        elif op==72: dec.setdefault((x[1],x[2]),{})[x[3]]=x[4] if n>4 else 1
        elif op==20: ty[x[1]]=('s',np.bool_)
        elif op==21: ty[x[1]]=('s',I if x[3] else U)
        elif op==22:
            if x[2]!=32: raise Skip('f16')
            ty[x[1]]=('s',F)
        elif op==23: ty[x[1]]=('v',x[2],x[3])
        elif op==28 or op==29:
            ty[x[1]]=('a',x[2])
            if op==28 and x[3] in V and V[x[3]]: alen[x[1]]=int(V[x[3]][0][0])
        elif op==30: ty[x[1]]=('t',x[2:])
        elif op==32: ty[x[1]]=('p',x[2],x[3])
        elif 19<=op<=39: ty[x[1]]=('o',)
        elif op==43: V[x[2]]=[np.full(LN,x[3],U).view(ty[x[1]][1])]
        elif op==41: V[x[2]]=[full(True,bool)]
        elif op==42: V[x[2]]=[full(False,bool)]
        elif op==44: V[x[2]]=sum((V[y] for y in x[3:]),[]) if ty[x[1]][0]=='v' else None
        elif op==46: V[x[2]]=zero(x[1])
        elif op==59: ptr[x[2]]=(x[2],ty[x[1]][2],[]); T[x[2]]=x[3]
    # blocks in order, each with the pixels that reach it
    kill=np.zeros(LN,bool); store={}; steps=0; writes=[np.zeros(LN,U)]
    cv=lambda a: [bits(z) for z in a]
    def flat(root,t,idx):   # byte offset of an access path
        off=np.zeros(LN,U); k=t
        for a in idx:
            q=ty[k]; c=V[a][0]
            if q[0]=='t': m=int(c[0]); off=off+U(dec[(k,m)][35]); k=q[1][m]
            elif q[0]=='a': off=off+c.view(U)*U(dec[k][6]); k=q[1]
            else: off=off+c.view(U)*U(4); k=q[1]
        return off,k
    def load(p):
        root,t,idx=ptr[p]; sc=T[root]
        if sc in(7,6,3) :
            vals=store.get(root) or zero(t)
            if vals is None: raise Skip('array register')
            k=t
            for a in idx:
                c=V[a][0]
                if (c!=c[0]).any(): vals=[np.choose(np.minimum(c.view(U),U(len(vals)-1)).astype(int),vals)] if len(vals)<=32 else None; k=ty[k][1]; continue
                vals=[vals[int(c[0])]]; k=ty[k][1]
            return vals
        if sc in(1,):
            h=mix(LANE^U((dec.get(root,{}).get(30,0)*64+dec.get(root,{}).get(11,99)*4096)&0xffffffff)); bi_=dec.get(root,{}).get(11); k=t; off=np.zeros(LN,U)
            for a in idx: off=off*U(8)+V[a][0].view(U)+U(1); k=ty[k][1]
            n=1 if ty[k][0]=='s' else ty[k][2]; dt=ty[k][1] if n==1 and ty[k][0]=='s' else ty[ty[k][1]][1]; r=[]
            for c in range(n):
                o=off if ty[k][0]=='s' else off*U(8)+U(c+1)
                if dt==F: v=rnd(mix(h+o),SPI); v=np.abs(np.where(np.isnan(v),F(1),v)) if bi_==15 else v; r.append(v)
                elif dt==np.bool_: r.append((mix(h+o)&U(1)).astype(bool))
                else: r.append((mix(h+o)%U(8)).view(dt))
            return r
        off,k=flat(root,t,idx); b=dec.get(root,{}).get(33,0); n=1 if ty[k][0]=='s' else ty[k][2] if ty[k][0]=='v' else None
        if n is None: return ('img',root)
        dt=ty[k][1] if ty[k][0]=='s' else ty[ty[k][1]][1]; r=[]
        for c in range(n):
            o=off+U(4*c)
            if b==c1b: q=np.where(o<len(c1)//4*4,c1a[np.minimum(o//4,len(c1a)-1)] if len(c1a) else U(0),U(0)).astype(U); r.append(q.view(dt)); continue
            h=mix(LANE+mix(o+U(b*1000003&0xffffffff)))
            if b==one_at[0] and dt==F: r.append(np.where(np.isin(o,one_at[1]),F(1),rnd(h,SPU)).astype(F)); continue
            r.append(rnd(h,SPU) if dt==F else (h%U(9)).view(dt) if dt!=np.bool_ else h&1)
        return r
    c1a=np.frombuffer(c1[:len(c1)//4*4],'<u4')
    f64=lambda a: a.astype(np.float64)
    def ext(e,a):
        x=a[0]; g=lambda bad,z: np.where(bad,GARB,z).astype(F)
        if e==4: return np.abs(x)
        if e==5: return np.abs(x.view(I)).view(x.dtype)
        if e in(1,2): return np.round(x)
        if e==3: return np.trunc(x)
        if e==8: return np.floor(x)
        if e==9: return np.ceil(x)
        if e==10: return x-np.floor(x)
        if e==13: return np.sin(x)
        if e==14: return np.cos(x)
        if e==29: return g((x>=128)|(x<=-126.5),np.exp2(x))
        if e==30: return g(x<=0,np.log2(np.where(x>0,x,F(1)))) if not np.isnan(x).any() else np.where(np.isnan(x),x,g(x<=0,np.log2(np.where(x>0,x,F(1)))))
        if e==31: return g(x<0,np.sqrt(x))
        if e==32: return g(x<=0,1/np.sqrt(x))
        if e==50: return (f64(a[0])*f64(a[1])+f64(a[2])).astype(F)
        if e in(37,79): return g(np.isnan(x)|np.isnan(a[1]),np.minimum(x,a[1]))
        if e in(40,80): return g(np.isnan(x)|np.isnan(a[1]),np.maximum(x,a[1]))
        if e in(43,81): return g(np.isnan(x)|np.isnan(a[1])|np.isnan(a[2]),np.minimum(np.maximum(x,a[1]),a[2]))
        if e==38: return np.minimum(x.view(U),a[1].view(U))
        if e==41: return np.maximum(x.view(U),a[1].view(U))
        if e==39: return np.minimum(x.view(I),a[1].view(I))
        if e==42: return np.maximum(x.view(I),a[1].view(I))
        if e==44: return np.minimum(np.maximum(x.view(U),a[1].view(U)),a[2].view(U))
        if e==45: return np.minimum(np.maximum(x.view(I),a[1].view(I)),a[2].view(I))
        raise Skip('ext %d'%e)
    B2={128:lambda a,b:a+b,130:lambda a,b:a-b,132:lambda a,b:a*b,194:lambda a,b:a>>(b&U(31)),196:lambda a,b:a<<(b&U(31)),197:lambda a,b:a|b,198:lambda a,b:a^b,199:lambda a,b:a&b}
    FB={129:lambda a,b:a+b,131:lambda a,b:a-b,133:lambda a,b:a*b,136:lambda a,b:a/b,141:lambda a,b:a-b*np.floor(a/b)}
    FC={180:lambda a,b:a==b,182:lambda a,b:(a!=b)&~np.isnan(a)&~np.isnan(b),183:lambda a,b:a!=b,184:lambda a,b:a<b,186:lambda a,b:a>b,188:lambda a,b:a<=b,190:lambda a,b:a>=b}
    for o,q in((181,180),(185,184),(187,186),(189,188),(191,190)): FC[o]=(lambda f:lambda a,b:f(a,b)|np.isnan(a)|np.isnan(b))(FC[q])
    IC={170:lambda a,b:a==b,171:lambda a,b:a!=b,172:lambda a,b:a.view(U)>b.view(U),173:lambda a,b:a.view(I)>b.view(I),174:lambda a,b:a.view(U)>=b.view(U),175:lambda a,b:a.view(I)>=b.view(I),176:lambda a,b:a.view(U)<b.view(U),177:lambda a,b:a.view(I)<b.view(I),178:lambda a,b:a.view(U)<=b.view(U),179:lambda a,b:a.view(I)<=b.view(I)}
    def call(fid,mask0):
        nonlocal kill,steps
        act={}; em={}; mask=None; seen=[]; lab=None; first=True; rv=None; body=fns[fid][1]; at={x[1]:j for j,x in enumerate(body) if x[0]&65535==248}; pc=0; again=0; rounds={}
        def edge(l,m):
            em[(lab,l)]=m; edge_(l,m)
        def edge_(l,m):   # a way back up: round again for the pixels that take it, the others' values kept as they were (seq)
            nonlocal pc,again,kill
            if l in seen:
                if not m.any(): return
                again+=1
                if rounds.setdefault(l,0)>=48: kill=kill|m; return   # (enough of it: those pixels count as gone, in both modules alike)
                rounds[l]+=1
                for q in seen[seen.index(l):]: act.pop(q,None)
                del seen[seen.index(l):]; pc=at[l]; act[l]=m; return
            act[l]=act.get(l,np.zeros(LN,bool))|m
        def seq():
            nonlocal pc
            while pc<len(body):
                x=body[pc]; pc+=1; o=x[0]&65535; r=x[2] if again and len(x)>2 and o not in(62,246,247,248,249,250,57,65,59) else None; old=V.get(r) if r else None; yield x
                new=V.get(r) if r else None
                if old is not None and new is not old and isinstance(old,list) and len(old)==len(new): V[r]=[np.where(mask,a,b) for a,b in zip(new,old)]
        for x in seq():
            op,n=x[0]&65535,x[0]>>16; steps+=1
            if op==248: lab=x[1]; mask=mask0.copy() if first else act.get(lab,np.zeros(LN,bool)); first=False; seen.append(lab); continue
            if op in(56,246,247,8,317): continue
            if op==249: edge(x[1],mask); continue
            if op==250:
                c=V[x[1]][0]; k2=[(x[2],mask&c),(x[3],mask&~c)]; k2.sort(key=lambda q:q[0] in seen)
                for l,q in k2: edge(l,q)
                continue
            if op in(252,4416,5380): kill|=mask; continue
            if op==99:   # an image written: what, where and by which pixels, folded into one output
                h=LANE.copy()
                for z in V[x[2]]+V[x[3]]: h=mix((h.astype(np.uint64)*np.uint64(31)+bits(z)).astype(U))
                writes[0]=np.where(mask,mix(writes[0]^h),writes[0]); continue
            if op==254: v=V[x[1]]; rv=[np.where(mask,p,q) for p,q in zip(v,rv)] if rv else list(v); continue
            if op==57:
                for q,z in zip(fns[x[3]][0],x[4:]): ptr[q]=ptr[z]; T[q]=7
                V[x[2]]=call(x[3],mask); continue
            if op in(253,255): continue
            if op==59: ptr[x[2]]=(x[2],ty[x[1]][2],[]); T[x[2]]=7; store[x[2]]=(list(V[x[4]]) if n>4 and V.get(x[4]) else zero(ty[x[1]][2])); continue
            if op==62:
                root,t,idx=ptr[x[1]]; v=V[x[2]]; old=store.get(root) or zero(t)
                if old is None: raise Skip('array out')
                if idx: c=V[idx[0]][0].view(U); store[root]=[np.where(mask&(c==U(q)),v[0],z) for q,z in enumerate(old)]
                else: store[root]=[np.where(mask,a,b) for a,b in zip(v,old)]
                continue
            if op==245:   # a phi: each pixel's value from the block it came from
                v=[z.copy() for z in V[x[3]]]
                for a,b in zip(x[5::2],x[6::2]):
                    q=em.get((b,lab)); v=[np.where(q,p,z) for p,z in zip(V[a],v)] if q is not None else v
                V[x[2]]=v; continue
            t=x[1]; r=x[2]; k=ty.get(t); dt=k[1] if k and k[0]=='s' else ty[k[1]][1] if k and k[0]=='v' else None; A=lambda j:V[x[j]]
            if op==65: root,bt,idx=ptr[x[3]]; ptr[r]=(root,t,idx+list(x[4:])); ptr[r]=(root,bt,ptr[r][2]); continue
            if op==61: V[r]=load(x[3]); continue
            if op in(86,83): V[r]=V[x[3]]; continue
            if op==100: V[r]=V[x[3]]; continue
            if op==12 and x[4] in(62,58):
                hf=lambda q:(q&U(0xffff)).astype(np.uint16).view(np.float16).astype(F)
                V[r]=[hf(A(5)[0].view(U)),hf(A(5)[0].view(U)>>U(16))] if x[4]==62 else [(A(5)[0].astype(np.float16).view(np.uint16).astype(U)|A(5)[1].astype(np.float16).view(np.uint16).astype(U)<<U(16)).view(dt)]; continue
            if op==12: a=[A(j) for j in range(5,n)]; v=[ext(x[4],[z[c] for z in a]) for c in range(len(a[0]))]; V[r]=[fl(z) if dt==F else z.view(dt) for z in v]; continue
            if op in FB: V[r]=[fl(FB[op](p,q)) for p,q in zip(A(3),A(4))]; continue
            if op==142: V[r]=[fl(p*A(4)[0]) for p in A(3)]; continue
            if op==148: V[r]=[fl(sum(p*q for p,q in zip(A(3),A(4))))]; continue
            if op==127: V[r]=[-p for p in A(3)]; continue
            if op==126: V[r]=[(U(0)-p.view(U)).view(dt) for p in A(3)]; continue
            if op==200: V[r]=[(~p.view(U)).view(dt) for p in A(3)]; continue
            if op in(201,202,203):   # bit fields, a count of 32 and an offset past the end too
                j=4 if op==201 else 3; v=A(3)[0].view(U); o_=A(j+1)[0].view(U)&U(31); c_=np.minimum(A(j+2)[0].view(U),U(32)-o_); mk=np.where(c_>=32,U(0xffffffff),(U(1)<<(c_&U(31)))-U(1)); o=[]
                for q in range(len(A(3))):
                    v=A(3)[q].view(U)
                    if op==201: z=(v&~(mk<<o_))|((A(4)[q].view(U)&mk)<<o_)
                    else: z=(v>>o_)&mk; z=np.where((op==202)&(c_>0)&((z>>(np.maximum(c_,U(1))-U(1))&U(1))>0),z|~mk,z)
                    o.append(z.astype(U).view(dt))
                V[r]=o; continue
            if op==195: V[r]=[(p.view(I)>>(q.view(U)&U(31)).view(I)).view(dt) for p,q in zip(A(3),A(4))]; continue
            if op in B2: V[r]=[B2[op](p.view(U),q.view(U)).view(dt) for p,q in zip(A(3),A(4))]; continue
            if op in FC: V[r]=[FC[op](p,q) for p,q in zip(A(3),A(4))]; continue
            if op in IC: V[r]=[IC[op](p.view(U),q.view(U)) for p,q in zip(A(3),A(4))]; continue
            if op==156: V[r]=[np.isnan(p) for p in A(3)]; continue
            if op==167: V[r]=[A(3)[0]&A(4)[0]]; continue
            if op==166: V[r]=[A(3)[0]|A(4)[0]]; continue
            if op==164: V[r]=[A(3)[0]==A(4)[0]]; continue
            if op==165: V[r]=[A(3)[0]!=A(4)[0]]; continue
            if op==168: V[r]=[~p for p in A(3)]; continue
            if op==169: c=A(3); p=A(4); q=A(5); V[r]=[np.where(c[j if len(c)>1 else 0],p[j],q[j]) for j in range(len(p))]; continue
            if op==124: V[r]=[p.view(dt) for p in A(3)]; continue
            if op==80: V[r]=sum((A(j) for j in range(3,n)),[]); continue
            if op==77: v=A(3); c=A(4)[0].view(U); V[r]=[np.choose(np.minimum(c,U(len(v)-1)).astype(int),v)]; continue
            if op==60: ptr[r]=('texel',x[3],x[4:]); continue
            if 227<=op<=242 and ptr[x[3]][0]=='texel':   # an atomic on an image: which image, where, what and by which pixels, folded into the writes; what was there before: made up
                h=mix(LANE^U(dec.get(ptr[x[3]][1],{}).get(33,0)*7919+op))
                for y in list(ptr[x[3]][2])+list(x[6:]):
                    for z in V[y]: h=mix((h.astype(np.uint64)*np.uint64(31)+bits(z)).astype(U))
                writes[0]=np.where(mask,mix(writes[0]^h),writes[0]); V[r]=[(mix(h)%U(64)).view(dt)]; continue
            if op==345:   # another pixel's value: a made-up number that depends on what was handed over and on which
                h=LANE.copy()
                for z in A(4)+A(5): h=mix((h.astype(np.uint64)*np.uint64(31)+bits(z)).astype(U))
                V[r]=[rnd(mix(h+U(c+1)),SPI) if dt==F else (mix(h+U(c+1))%U(64)).view(dt) for c in range(1 if k[0]=='s' else k[2])]; continue
            if op==205: V[r]=[np.bitwise_count(p.view(U)).astype(U).view(dt) for p in A(3)]; continue
            if op==81:
                v=A(3)
                if n!=5 or isinstance(v,tuple): raise Skip('extract')
                V[r]=[v[x[4]]]; continue
            if op==82:
                if n!=6: raise Skip('insert')
                v=list(A(4)); v[x[5]]=A(3)[0]; V[r]=v; continue
            if op==79: v=A(3)+A(4); V[r]=[v[j] for j in x[5:]]; continue
            if op==111: V[r]=[p.view(I).astype(F) for p in A(3)]; continue
            if op==112: V[r]=[p.view(U).astype(F) for p in A(3)]; continue
            if op==110: V[r]=[np.where((p>=-2147483648.0)&(p<2147483648.0),np.trunc(np.nan_to_num(p,nan=0,posinf=0,neginf=0)).clip(-2147483648,2147483520).astype(I),I(7777)).view(dt) for p in A(3)]; continue
            if op==109: V[r]=[np.where((p>-1)&(p<4294967296.0),np.trunc(np.nan_to_num(p,nan=0,posinf=0,neginf=0)).clip(0,4294967040).astype(U),U(7777)).view(dt) for p in A(3)]; continue
            if 207<=op<=215: V[r]=[fl(np.abs(p*F(.37)) if op in(209,212,215) else p*F(.37)) for p in A(3)]; continue
            if 87<=op<=97 or 103<=op<=107:
                h=LANE.copy()
                for j in range(3,5 if op in(87,88) and os.environ.get('NOLOD') else n):
                    if j==(6 if op in(89,90,93,94,96,97) else 5) and op<100: h=mix(h+U(x[j])); continue
                    v=V[x[j]]
                    if v is None: continue
                    if isinstance(v,tuple): h=mix(h^U(dec.get(v[1],{}).get(33,0)*7919)); continue
                    for z in v: h=mix((h.astype(np.uint64)*np.uint64(31)+bits(z)).astype(U))
                nn=1 if k[0]=='s' else k[2]; o=[]
                for c in range(nn):
                    q=mix(h+U(c+1)); o.append((q.astype(np.float64)/2**32).astype(F) if op in(89,90,93,94,97) else rnd(q,SPI) if dt==F else (q%U(64)).view(dt))
                V[r]=o; continue
            raise Skip('op %d'%op)
        return rv
    call(entry,np.ones(LN,bool))
    res={'kill':[kill],'writes':writes}
    for v,s in T.items():
        if s==3 and v in store: d=dec.get(v,{}); res[(d.get(30,-1),d.get(32,0),d.get(11,-1))]=store[v]
    return res,steps
def one(l):
    a,b,nm,cb,hx=l.split();
    if open(a,'rb').read()==open(b,'rb').read(): return nm,'untouched',0,0,0
    c1=b'' if hx=='-' else bytes.fromhex(hx)
    sc=whole(a) if SCALE else (None,[])
    try: (p,sa),(q,sb)=run(a,int(cb),c1,0,sc),run(b,int(cb),c1,0,sc)
    except Skip as e: return nm,'skip',str(e),0,0
    if p.keys()!=q.keys(): return nm,'diff','outputs %s %s'%(p.keys(),q.keys()),0,0
    ok=~p['kill'][0]; bad=(p['kill'][0]!=q['kill'][0])
    for k in p:
        for u,v in zip(p[k],q[k]): bad|=ok&(bits(u)!=bits(v))
    fin=np.mean([np.mean(np.isfinite(v[ok])) if ok.any() else 1 for k in p if k!='kill' for v in p[k] if v.dtype==F] or [1])
    return nm,'diff' if bad.any() else 'same',int(bad.sum()),float(fin),(sa,sb,float(ok.mean()))
if __name__=='__main__':
    L=open(sys.argv[1]).read().splitlines()
    L.sort(key=lambda l:-os.path.getsize(l.split()[0]))   # (the largest first: no long tail)
    with ProcessPoolExecutor(int(os.environ.get('JOBS','18'))) as ex: R=list(ex.map(one,L,chunksize=1))
    import collections
    c=collections.Counter(r[1] for r in R); print(dict(c),'pixels each',LN,'ftz' if FTZ else '','; skipped:',dict(collections.Counter(r[2] for r in R if r[1]=='skip')))
    s=[r for r in R if r[1]=='same']
    if s: print('finite outputs %.2f, pixels kept %.2f, steps %d -> %d'%(sum(r[3] for r in s)/len(s),sum(r[4][2] for r in s)/len(s),sum(r[4][0] for r in s),sum(r[4][1] for r in s)))
    for r in [r for r in R if r[1]=='diff'][:12]: print(r[:4])
    sys.exit(c.get('diff',0)>0)
