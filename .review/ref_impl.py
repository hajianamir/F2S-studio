import math

# ---------- Independent reference implementation (transcribed from standards/handbooks) ----------
# Mirrors constants of core/include/fire_protection/units.hpp
GPM_TO_M3S = 0.0000630902
FT_H2O_PER_PSI = 1.0/0.4335275
GPM_TO_CFS = 1.0/7.4805194805
M_H2O_TO_PSI = 9.80665/6.89475729
G_SI = 9.80665
HW_C=4.52; HW_EF=1.85; HW_ED=4.87; HW_N=1.85
PI=math.pi

def hw_psi(q,L,c,d):
    if L<=0 or c<=0 or d<=0: return 0.0
    a=abs(q)
    if a<1e-9: return 0.0
    hf=HW_C*L*a**HW_EF/(c**HW_EF*d**HW_ED)
    return math.copysign(hf/FT_H2O_PER_PSI,q)

def dw_psi(q,Lft,eps_mm,d_in,T=20.0):
    if Lft<=0 or d_in<=0: return 0.0
    a=abs(q)
    if a<1e-9: return 0.0
    Q=a*GPM_TO_M3S; d=d_in*0.0254; L=Lft*0.3048; eps=eps_mm*0.001
    A=PI*d*d/4; v=Q/A
    nu=1.004e-6*math.exp(-0.02*(T-20.0))
    Re=v*d/nu
    if Re<2300: f=64/Re
    else: f=0.25/(math.log10(eps/(3.7*d)+5.74/Re**0.9)**2)
    hf=f*(L/d)*(v*v/(2*G_SI))
    return math.copysign(hf*M_H2O_TO_PSI,q)

def q_spr(k,p): return k*math.sqrt(p) if k>0 and p>0 else 0.0

# ---------- tree solver (mirrors core/src/hydraulics.cpp solve_tree_network) ----------
def solve_tree(nodes,pipes):
    N=len(nodes); E=len(pipes)
    idx={n['id']:i for i,n in enumerate(nodes)}
    adj=[[] for _ in range(N)]
    for e,p in enumerate(pipes):
        s,en=idx[p['start']],idx[p['end']]
        adj[s].append((en,e)); adj[en].append((s,e))
    roots=[i for i,n in enumerate(nodes) if n['source']]
    if len(roots)!=1: return None
    root=roots[0]
    parent=[-1]*N; ppipe=[-1]*N; order=[]; vis=[0]*N; q=[root]; vis[root]=1
    while q:
        u=q.pop(0); order.append(u)
        for v,e in adj[u]:
            if not vis[v]: vis[v]=1; parent[v]=u; ppipe[v]=e; q.append(v)
    if not all(vis): return None
    post=list(reversed(order))
    MINP=7.0
    p=[max(n['min_pressure'],MINP) if n['k']>0 else 0.0 for n in nodes]
    def demand():
        return [q_spr(n['k'],p[i]) if n['k']>0 else n['fixed'] for i,n in enumerate(nodes)]
    converged=False; src_p=0.0
    for it in range(1,501):
        d=demand(); sub=d[:]
        for u in post:
            for v,e in adj[u]:
                if v!=parent[u] and parent[v]==u: sub[u]+=sub[v]
        path=[0.0]*N
        for u in order:
            if parent[u]<0: continue
            pipe=pipes[ppipe[u]]; L=pipe['length']+pipe['fit']
            fric=hw_psi(sub[u],L,pipe['c'],pipe['d'])
            elev=(nodes[u]['elev']-nodes[parent[u]]['elev'])*0.4335275
            path[u]=path[parent[u]]+fric+elev
        req=0.0
        for i,n in enumerate(nodes):
            if n['k']>0 or n['fixed']>0: req=max(req,p[i]+path[i])
        src_p=max(req,0.0)
        pn=[0.0]*N
        for u in order:
            if parent[u]<0: pn[u]=src_p; continue
            pipe=pipes[ppipe[u]]; L=pipe['length']+pipe['fit']
            fric=hw_psi(sub[u],L,pipe['c'],pipe['d'])
            elev=(nodes[u]['elev']-nodes[parent[u]]['elev'])*0.4335275
            pn[u]=pn[parent[u]]-(fric+elev)
        md=max(abs(pn[i]-p[i]) for i in range(N)); p=pn
        if md<1e-6: converged=True; break
    d=demand(); sub=d[:]
    for u in post:
        for v,e in adj[u]:
            if v!=parent[u] and parent[v]==u: sub[u]+=sub[v]
    pres={nodes[i]['id']:p[i] for i in range(N)}
    flows={}
    for u in order:
        if parent[u]<0: continue
        e=ppipe[u]; flows[pipes[e]['id']]=sub[u]
    total=sum(d[i] for i,n in enumerate(nodes) if not n['source'])
    return {'ok':converged,'src_p':src_p,'pres':pres,'flows':flows,'demand':d,'subtree':sub,'total':total}

# ---------- GGA grid solver (mirrors solve_grid_network_hardy_cross) ----------
def solve_grid(nodes,pipes,maxit=200):
    N=len(nodes); E=len(pipes)
    idx={n['id']:i for i,n in enumerate(nodes)}
    eu=[idx[p['start']] for p in pipes]; ev=[idx[p['end']] for p in pipes]
    src=[i for i,n in enumerate(nodes) if n['source']][0]
    unk=[i for i in range(N) if i!=src]; pos={u:k for k,u in enumerate(unk)}; M=len(unk)
    R=[]
    for p in pipes:
        L=p['length']+p['fit']; c=p['c']; d=p['d']
        head=4.52*L/(c**1.85*d**4.87); R.append(head/FT_H2O_PER_PSI)
    MINP=7.0
    D=[0.0]*N; pw=[0.0]*N; Q=[0.5]*E
    for i,n in enumerate(nodes):
        if n['source']: D[i]=0.0
        elif n['k']>0: D[i]=q_spr(n['k'],max(n['min_pressure'],MINP))
        else: D[i]=n['fixed']
    converged=False
    for it in range(1,maxit+1):
        F=[0.0]*M; A=[[0.0]*M for _ in range(M)]
        for e in range(E):
            q0=Q[e]; hf0=R[e]*abs(q0)**(HW_N-1)*q0
            t=1.0/(HW_N*R[e]*abs(q0)**(HW_N-1)); c0=q0-t*hf0
            qe=t*(pw[eu[e]]-pw[ev[e]])+c0
        # rebuild F with final qe list
        F=[0.0]*M
        Qe=[0.0]*E
        for e in range(E):
            q0=Q[e]; hf0=R[e]*abs(q0)**(HW_N-1)*q0
            t=1.0/(HW_N*R[e]*abs(q0)**(HW_N-1)); c0=q0-t*hf0
            Qe[e]=t*(pw[eu[e]]-pw[ev[e]])+c0
        for k in range(N):
            if k not in pos: continue
            net=0.0
            for e in range(E):
                if ev[e]==k: net+=Qe[e]
                if eu[e]==k: net-=Qe[e]
            F[pos[k]]=net-D[k]
        for e in range(E):
            i,j=eu[e],ev[e]
            q0=Q[e]
            t=1.0/(HW_N*R[e]*abs(q0)**(HW_N-1))
            if j in pos:
                jj=pos[j]
                if i in pos:
                    ii=pos[i]; A[jj][ii]+=t; A[jj][jj]-=t
                else: A[jj][jj]-=t
            if i in pos:
                ii=pos[i]
                if j in pos:
                    jj=pos[j]; A[ii][ii]-=t; A[ii][jj]+=t
                else: A[ii][ii]-=t
        # gaussian elim partial pivot
        x=[0.0]*M
        for col in range(M):
            piv=max(range(col,M),key=lambda r:abs(A[r][col]))
            A[col],A[piv]=A[piv],A[col]; F[col],F[piv]=F[piv],F[col]
            if abs(A[col][col])<1e-14: continue
            for r in range(M):
                if r==col: continue
                fac=A[r][col]/A[col][col]
                for kk in range(col,M): A[r][kk]-=fac*A[col][kk]
                F[r]-=fac*F[col]
        for i in range(M):
            if abs(A[i][i])>1e-14: x[i]=F[i]/A[i][i]
        mdp=0.0
        for k,u in enumerate(unk): pw[u]-=x[k]; mdp=max(mdp,abs(x[k]))
        mdq=0.0
        for e in range(E):
            q0=Q[e]; hf0=R[e]*abs(q0)**(HW_N-1)*q0
            t=1.0/(HW_N*R[e]*abs(q0)**(HW_N-1)); c0=q0-t*hf0
            qn=t*(pw[eu[e]]-pw[ev[e]])+c0
            mdq=max(mdq,abs(qn-q0)); Q[e]=qn
        if mdp<1e-9 and mdq<1e-9: converged=True; break
    crit=None; mdp=None
    for j,n in enumerate(nodes):
        if n['k']>0 or n['fixed']>0:
            if crit is None or pw[j]<mdp: crit=j; mdp=pw[j]
    crit_min=max(nodes[crit]['min_pressure'],MINP) if crit is not None else MINP
    deficit=max(crit_min-mdp,0.0)
    pfinal=[pw[i]+deficit for i in range(N)]
    src_p=pw[src]+deficit
    total=sum(D[i] for i,n in enumerate(nodes) if not n['source'])
    return {'ok':converged,'it':it,'src_p':src_p,'pres':pfinal,'Q':Q,'D':D,'crit':crit,'deficit':deficit}

results=[]
def check(label,actual,expected,tol):
    ok=abs(actual-expected)<=tol
    results.append((label,ok,actual,expected,tol))
    print(("PASS" if ok else "FAIL"),label,":",actual,"expected",expected,"tol",tol)

# 1 Hazen-Williams golden
check("HW 100gpm/C120/2.067in/100ft [psi]", hw_psi(100,100,120,2.067), 4.073, 0.02)
# 2 sprinkler flow
check("Q=5.6*sqrt(10)", q_spr(5.6,10.0), 17.709, 0.001)

# 3 tree continuity network
nodes=[{'id':'SRC','elev':0,'k':0,'min_pressure':0,'fixed':0,'source':True},
       {'id':'N1','elev':10,'k':5.6,'min_pressure':7,'fixed':0,'source':False},
       {'id':'N2','elev':10,'k':5.6,'min_pressure':7,'fixed':0,'source':False},
       {'id':'N3','elev':10,'k':5.6,'min_pressure':7,'fixed':0,'source':False}]
pipes=[{'id':'P_SRC','start':'SRC','end':'N1','length':50,'fit':0,'c':120,'d':2.067},
       {'id':'P12','start':'N1','end':'N2','length':12,'fit':0,'c':120,'d':1.380},
       {'id':'P23','start':'N2','end':'N3','length':12,'fit':0,'c':120,'d':1.049}]
r=solve_tree(nodes,pipes)
print("tree:",r['ok'],"src_p",r['src_p'],"pres",r['pres'],"flows",r['flows'],"total",r['total'])
check("tree P_SRC == sum sprinklers", r['flows']['P_SRC'], sum(r['demand'][1:]), 0.05)
check("tree N3 at 7 psi", r['pres']['N3'], 7.0, 0.05)
check("tree src>=N3", r['src_p'], r['pres']['N3'], 1e-9) if r['src_p']>=r['pres']['N3'] else None
results.append(("tree src>=N3", r['src_p']>=r['pres']['N3'], r['src_p'], r['pres']['N3'], 0))
print(("PASS" if r['src_p']>=r['pres']['N3'] else "FAIL"),"tree src>=N3")

# 4 grid continuity
gnodes=[{'id':'SRC','elev':0,'k':0,'min_pressure':0,'fixed':0,'source':True},
        {'id':'G1','elev':12,'k':5.6,'min_pressure':10,'fixed':0,'source':False},
        {'id':'G2','elev':12,'k':5.6,'min_pressure':10,'fixed':0,'source':False},
        {'id':'G4','elev':12,'k':5.6,'min_pressure':10,'fixed':0,'source':False},
        {'id':'G3','elev':12,'k':5.6,'min_pressure':10,'fixed':0,'source':False}]
gpipes=[{'id':'P_FEED','start':'SRC','end':'G1','length':40,'fit':0,'c':120,'d':2.5},
        {'id':'P12','start':'G1','end':'G2','length':20,'fit':0,'c':120,'d':1.5},
        {'id':'P24','start':'G2','end':'G4','length':20,'fit':0,'c':120,'d':1.5},
        {'id':'P43','start':'G4','end':'G3','length':20,'fit':0,'c':120,'d':1.5},
        {'id':'P31','start':'G3','end':'G1','length':20,'fit':0,'c':120,'d':1.5}]
g=solve_grid(gnodes,gpipes)
print("grid ok",g['ok'],"it",g['it'],"src_p",g['src_p'],"pres",dict(zip([n['id'] for n in gnodes],g['pres'])),"Q",g['Q'])
maxflow=max(abs(q) for q in g['Q'])
results.append(("grid maxflow>1", maxflow>1.0, maxflow, 1.0, 0))
print(("PASS" if maxflow>1.0 else "FAIL"),"grid maxflow",maxflow)
# continuity residuals
idx={n['id']:i for i,n in enumerate(gnodes)}
net=[0.0]*len(gnodes)
for e,p in enumerate(gpipes):
    si,ei=idx[p['start']],idx[p['end']]
    net[si]-=g['Q'][e]; net[ei]+=g['Q'][e]
for i,n in enumerate(gnodes):
    if not n['source']: net[i]-=g['D'][i]
resid=max(abs(x) for i,x in enumerate(net) if not gnodes[i]['source'])
results.append(("grid continuity residual", resid, 0.0, 0.1, 0))
print(("PASS" if resid<0.1 else "FAIL"),"grid continuity residual",resid)
for i,n in enumerate(gnodes):
    if not n['source']:
        results.append((f"grid {n['id']}>=10psi", g['pres'][i], 10.0, 9.9, 0))
        print(("PASS" if g['pres'][i]>=9.9 else "FAIL"),f"grid {n['id']}",g['pres'][i])

# 5 NAC bench04
def nac(nominal,r_per_kft,apps):
    apps=sorted(apps,key=lambda a:a[1])
    Itot=sum(a[0] for a in apps)
    r=r_per_kft/1000.0
    rem=Itot; prev=0.0; drop=0.0
    for I,d in apps:
        seg=d-prev
        if seg>0: drop+=rem*(2*seg*r)
        rem-=I; prev=d
    eol=nominal-drop
    return Itot,drop,eol
Itot,drop,eol=nac(24.0,3.07,[(0.12,i*25.0) for i in range(1,11)])
check("Bench04 Itot",Itot,1.20,1e-9)
check("Bench04 drop",drop,1.0131,0.001)
check("Bench04 eol",eol,22.987,0.001)
# manual segment print
print("NAC segments:",end=" ")
apps=[(0.12,i*25.0) for i in range(1,11)]; rem=1.2; prev=0.0; r=3.07/1000
for I,d in apps:
    seg=d-prev
    print(round(rem*(2*seg*r),6),end=" ")
    rem-=I; prev=d
print()

# 6 battery
def battery(sby,sby_h,alm,alm_min,margin,temp):
    sa=sby*sby_h; aa=alm*(alm_min/60.0); raw=sa+aa
    m=max(margin,1.20)
    der=1.0 if temp>=25 else 1.0+0.010*(25.0-temp)
    return sa,aa,raw,der,raw*m*der
for label,args,exp in [
    ("battery 25C",(0.2,24,1,5,1.2,25),(4.8,0.0833333333,4.88333333,1.0,5.86)),
    ("battery 0C",(0.2,24,1,5,1.2,0),(4.8,0.0833333333,4.88333333,1.25,7.325)),
    ("battery voice",(0.2,24,1,15,1.2,25),(4.8,0.25,5.05,1.0,6.06))]:
    res=battery(*args)
    print(label,res)
    for k,e in enumerate(exp): check(label+f"[{k}]",res[k],e,0.001 if k<4 else 0.001)

# 7 seismic
def seismic(sds,ip,wp,ang):
    cp=0.5*sds*ip; fpw=cp*wp
    rad=math.radians(ang); s=math.sin(rad)
    return cp,fpw,(fpw/s if s>1e-6 else 0.0)
for label,args,exp in [
    ("seismic ex1",(0.5,1.0,1000,45),(0.25,250,353.5534)),
    ("seismic ex2",(1.0,1.5,1000,45),(0.75,750,1060.6602)),
    ("seismic ex3",(0.4,1.5,1200,30),(0.30,360,720.0))]:
    res=seismic(*args)
    print(label,res)
    for k,e in enumerate(exp): check(label+f"[{k}]",res[k],e,0.01 if k==2 else 1e-9)

# 8 pump curve anchors
def fit(Qr,H0,Hr,H150):
    dr=H0-Hr; d150=H0-H150
    m=math.log(d150/dr)/math.log(1.5); k=dr/Qr**m
    return k,m
k,m=fit(1500,120,100,72)
check("pump k",k,2.775262e-06,1e-12)
check("pump m",m,2.159172,1e-6)
def head(q,H0,k,m): return H0-k*q**m
check("pump H(0)",head(0,120,k,m),120,1e-9)
check("pump H(1500)",head(1500,100,k,m),100,1e-9)
check("pump H(2250)",head(2250,100,k,m),72,1e-9)

# operating point for the pump test network (single sprinkler tree: SRC->N1, K=5.6, d=2.067,L=50)
def supply_point(nodes,pipes,P):
    return solve_tree(nodes,pipes)  # pressure not parameterized in ref; recompute manually below
# Manual: single pipe SRC-N1, sprinkler at N1: P_src - hf(Q) = P_spr; Q=5.6*sqrt(P_spr); hf=hw(Q)
def op_point(H0,Hr,H150,Qr,suction=0.0):
    k,m=fit(Qr,H0,Hr,H150)
    def g(P):
        # solve sprinkler+pipe at supply P: guess
        ps=P; 
        for _ in range(100):
            Q=q_spr(5.6,ps)
            hf=hw_psi(Q,50,120,2.067)
            ps_new=P-hf
            if abs(ps_new-ps)<1e-12: break
            ps=ps_new
        Q=q_spr(5.6,ps)
        return P-(suction+head(Q,120,k,m)),Q,ps
    glo,Ql,pl=g(0.0); ghi,Qh,ph=g(suction+head(0,120,k,m))
    lo,hi=0.0,suction+head(0,120,k,m)
    for it in range(300):
        mid=0.5*(lo+hi); gm,Qm,pm=g(mid)
        if abs(gm)<1e-10 or hi-lo<1e-10: break
        if (gm<0)==(glo<0): lo=mid
        else: hi=mid
    gm,Qm,pm=g(mid)
    return Qm,pm,head(Qm,120,k,m),it
Qm,pm,hp,it=op_point(120,100,72,1500)
print("op point:",Qm,pm,hp,it)
check("op flow",Qm,172.457051,1e-4)
check("op pressure",pm,119.812638,1e-4)

# 9 Swamee-Jain vs Colebrook
def colebrook(Re,epsd):
    # f = -2 log10(eps/3.7 + 2.51/(Re sqrt f)) fixed point
    f=0.02
    for _ in range(100):
        fn=-2*math.log10(epsd/3.7+2.51/(Re*math.sqrt(f)))
        if abs(fn-f)<1e-13: break
        f=fn
    return f
def sj(Re,epsd): return 0.25/(math.log10(epsd/3.7+5.74/Re**0.9)**2)
print("Swamee-Jain vs Colebrook max rel err:")
mx=0
for Re in [1e4,1e5,1e6]:
    for epsd in [1e-4,1e-3,1e-2]:
        a=colebrook(Re,epsd); b=sj(Re,epsd); err=abs(a-b)/a
        mx=max(mx,err)
        print(f" Re={Re} eps/D={epsd}: Colebrook={a:.6f} SJ={b:.6f} err={err:.2e}")
print("max err:",mx)

# 10 viscosity model vs handbook
print("nu model vs handbook:")
for T in [0,20,40,60]:
    model=1.004e-6*math.exp(-0.02*(T-20))
    handbook={0:1.787e-6,20:1.004e-6,40:0.658e-6,60:0.475e-6}[T]
    print(f" T={T}: model={model:.3e} handbook={handbook:.3e} err={abs(model-handbook)/handbook*100:.1f}%")

# 11 GGA Q->0 edge case: dead-end branch with no demand
edgenodes=[{'id':'SRC','elev':0,'k':0,'min_pressure':0,'fixed':0,'source':True},
           {'id':'A','elev':0,'k':5.6,'min_pressure':7,'fixed':0,'source':False},
           {'id':'DEAD','elev':0,'k':0,'min_pressure':0,'fixed':0,'source':False}]
edgepipes=[{'id':'P1','start':'SRC','end':'A','length':10,'fit':0,'c':120,'d':2.0},
           {'id':'P2','start':'A','end':'DEAD','length':10,'fit':0,'c':120,'d':1.0}]
try:
    eg=solve_grid(edgenodes,edgepipes)
    print("dead-end grid ok",eg['ok'],"Q",eg['Q'],"has NaN",any(math.isnan(q) for q in eg['Q']))
except Exception as ex:
    print("dead-end grid EXCEPTION:",type(ex).__name__,ex)

# 12 grid sloped elevation: single loop with 10 ft elevation difference, compare pressure split vs tree-equivalent
slopenodes=[{'id':'SRC','elev':0,'k':0,'min_pressure':0,'fixed':0,'source':True},
            {'id':'HIGH','elev':10,'k':5.6,'min_pressure':7,'fixed':0,'source':False},
            {'id':'LOW','elev':0,'k':5.6,'min_pressure':7,'fixed':0,'source':False}]
print("---- done ----")