"""True desync: where each enemy is in the joined game against where it was in the host's game at that same moment."""
import sys,bisect,collections
def load(p):
    d=collections.defaultdict(list)
    for l in open(p):
        f=l.strip().split(',')
        if len(f)==5:
            try: t,i,x,y,z=map(float,f)
            except ValueError: continue
            d[int(i)].append((t,x,y,z))
    return d
h,j=load(sys.argv[1]),load(sys.argv[2]); err=[]; mov=[]; near=[]; P=[d.pop(0,[]) for d in (h,j)]
def pd(p,t):
    best=1e9
    for v in P:
        if v:
            k=min(bisect.bisect(v,(t,)),len(v)-1); best=min(best,sum((p[n]-v[k][n+1])**2 for n in range(3))**.5)
    return best
far=[]; per=collections.Counter()
for i,js in j.items():
    hs=h.get(i)
    if not hs: continue
    ts=[a[0] for a in hs]
    for t,x,y,z in js:
        k=bisect.bisect(ts,t)
        if k==0 or k==len(ts) or ts[k]-ts[k-1]>.2: continue
        a,b=hs[k-1],hs[k]; f=(t-a[0])/(b[0]-a[0])
        p=[a[n]+(b[n]-a[n])*f for n in (1,2,3)]
        e=((x-p[0])**2+(y-p[1])**2+(z-p[2])**2)**.5
        sp=sum((b[n]-a[n])**2 for n in (1,2,3))**.5/(b[0]-a[0]); err.append(e); per[i]=max(per[i],e)
        if sp>30: mov.append(e)
        D=pd(p,t)
        if D<3000: near.append(e)
        if e>120: far.append((round(e),round(D/100),i))
def show(n,e):
    e.sort(); print(f"{n}: {len(e)} samples" + (f", median {e[len(e)//2]:.1f} cm, 99% within {e[int(len(e)*.99)]:.1f} cm, worst {e[-1]:.1f} cm" if e else ""))
print("enemies compared",len(per)); show("all",err); show("moving",mov); show("within 30 m of a player",near); print("over 1.2 m apart:",len(far),"samples; nearest of them to a player:",min((f[1] for f in far),default=None),"m"); print("worst enemies",per.most_common(4))
