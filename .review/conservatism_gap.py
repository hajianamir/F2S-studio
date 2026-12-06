import math
# Reference implementation: network pressure-flow under "fixed design demand" versus full pressure-dependent model.
# Tree: source + pipe architecture; all pipes HW C=120; sprinkler nodes K=5.6, Pmin=7.
# The suite's grid solver uses fixed draw-offs D = K*sqrt(Pmin) then raises the whole solution
# by the deficit at the critical node. Here we quantify the conservative bias.

def hw_head(q,L,c=120,d=2.067):
    hf = 4.52*L*abs(q)**1.85/(c**1.85*d**4.87)
    return hf

# A single dead-end branch: source -> sprinkler (grid-theoretic comparison of critical-node anchoring)
L=50.0
# Full model: an implicit system solve with 2.067 in pipe, . Actually single path: solve psi_src - hf(Q)=P_spr, Q=5.6*sqrt(P_spr)
def solve(implicit=True):
    lo,hi=7.0,200.0
    for _ in range(200):
        mid=0.5*(lo+hi)
        Q=5.6*math.sqrt(mid)
        h=hw_head(Q,L)
        if mid-h>0: lo=mid
        else: hi=mid
    P=0.5*(lo+hi); Q=5.6*math.sqrt(P); return P,Q
P,Q=solve()
print("Full pressure-dependent (analytical): P_run=%.6f psi, Q=%.6f gpm"%(P,Q))

# Suite's grid approach (fixed design demand at 7 psi, then pressure shift):
D=5.6*math.sqrt(7.0)
# with source gauge 0: pipe Q=D -> hf=hw_head(D); pressures relative to the 7 psi anchor
hf=hw_head(D,L)
Pg=7.0+hf
print("Fixed demand at 7 psi then shift: critical node=7.000000 psi,", "source=%.6f psi"%(7.0+hf),", Q=%.6f gpm"%(D))
