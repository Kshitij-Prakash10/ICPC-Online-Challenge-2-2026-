#!/usr/bin/env python3
"""Tester's stress/adversarial generator for Problem A (independent of the solvers' generators).

usage: gen_stress.py FAMILY N SEED [--slack X] [--planted FILE] > instance

Every instance is built around a planted permutation P (edges forward in P, every window
contains P's position, B >= Cost(P)), so a valid order always exists.  Budget is
B = floor(Cost(P) * (1 + slack)); default slack 0 (B exactly the planted cost).

Families
  rand        random O / prices / matrices / DAG / windows, planted random order
  deepunlock  chains of k "hub" agents (huge O, tiny p_in: bad Smith ratio) that must all run
              before a large group of "reader" agents (O~0, huge p_in).  The planted order runs
              each hub chain right before its readers; myopic ratio greedy wants hubs last.
  entangled   narrow windows (width 1-3 around P) plus dense short-range precedence, cost-tight
  riskgain    every high-S arc has R=1, every low-S arc R=0; loose budget
  zeroout     70% of agents have O=0; p_in spans 1..10000; cost-tight
  skew        prices in {1, 10000}, O in {0, 50000}, L0=200000; cost-tight (huge costs)
  ties        all agents identical (O, prices, Q), S and R constant -> all orders tie
  sparsegain  Q = 0 for every agent, S = 0 except ~N random arcs (0.001..100), loose budget:
              Q + G starts at 0, so log-score deltas are infinite until a gain arc is used
  sidney      Sidney-style modules: each module root is bad-ratio, members good-ratio, members
              in a precedence chain; planted order = modules sorted by aggregate ratio
"""
import math, random, sys

fam, N, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
slack = 0.0
if '--slack' in sys.argv:
    slack = float(sys.argv[sys.argv.index('--slack') + 1])
rnd = random.Random(f"stress:{fam}:{N}:{seed}")

def real(x, hi=100.0):
    x = min(max(x, 0.0), hi)
    v = round(x, rnd.choice([0, 1, 2, 3]))
    s = f"{v:.3f}".rstrip('0').rstrip('.')
    return s if s else "0"

def li(lo, hi):  # log-uniform int
    return max(lo, min(hi, int(round(math.exp(rnd.uniform(math.log(lo), math.log(hi)))))))

L0 = rnd.randint(1, 200000)
O = [li(1, 50000) - (1 if rnd.random() < 0.1 else 0) for _ in range(N)]
W = [li(1, 10000) for _ in range(N)]
PO = [li(1, 10000) for _ in range(N)]
Q = [rnd.uniform(0, 100) for _ in range(N)]
edges = set()
P = list(range(N)); rnd.shuffle(P)
wmode = 'random'

if fam == 'deepunlock':
    P = []
    i = 0
    groups = []
    while i < N:
        k = min(N - i, rnd.randint(2, 6))           # hub chain depth
        r = min(N - i - k, rnd.randint(3, 25))      # readers
        hubs = list(range(i, i + k)); readers = list(range(i + k, i + k + r)); i += k + r
        for h in hubs: O[h] = li(20000, 50000); W[h] = li(1, 5)
        for x in readers: O[x] = li(1, 5) - 1; W[x] = li(3000, 10000)
        for a, b in zip(hubs, hubs[1:]): edges.add((a, b))
        if readers:
            for x in readers: edges.add((hubs[-1], x))
        groups.append(hubs + sorted(readers, key=lambda x: O[x] / W[x]))
    groups.sort(key=lambda g: sum(O[x] for x in g) / sum(W[x] for x in g))
    P = [x for g in groups for x in g]
    L0 = rnd.randint(1, 2000)
elif fam == 'sidney':
    P = []; i = 0; mods = []
    while i < N:
        k = min(N - i, rnd.randint(2, 10)); m = list(range(i, i + k)); i += k
        O[m[0]] = li(5000, 50000); W[m[0]] = li(1, 20)
        for x in m[1:]: O[x] = li(1, 200); W[x] = li(500, 10000)
        for a, b in zip(m, m[1:]): edges.add((a, b))   # chain root -> m1 -> m2 ...
        mods.append(m)
    mods.sort(key=lambda m: sum(O[x] for x in m) / sum(W[x] for x in m))
    P = [x for m in mods for x in m]
elif fam == 'zeroout':
    for a in range(N):
        if rnd.random() < 0.7: O[a] = 0
    P.sort(key=lambda a: (O[a] / W[a]) * math.exp(rnd.gauss(0, 0.5)))
elif fam == 'skew':
    L0 = 200000
    for a in range(N):
        O[a] = rnd.choice([0, 50000]); W[a] = rnd.choice([1, 10000]); PO[a] = rnd.choice([1, 10000])
    P.sort(key=lambda a: (O[a] + 1) / W[a] * math.exp(rnd.gauss(0, 0.3)))
elif fam == 'ties':
    for a in range(N):
        O[a] = 100; W[a] = 10; PO[a] = 10; Q[a] = 50
elif fam == 'entangled':
    P.sort(key=lambda a: (O[a] / W[a]) * math.exp(rnd.gauss(0, 1.0)))
    wmode = 'narrow'
elif fam == 'sparsegain':
    Q = [0.0] * N
elif fam in ('rand', 'riskgain'):
    pass
else:
    sys.exit("unknown family " + fam)

pos = [0] * N
for k, a in enumerate(P): pos[a] = k

# extra random precedence edges consistent with P
if fam == 'entangled':
    for k in range(N):
        for d in (1, 2, 3):
            if k + d < N and rnd.random() < 0.5: edges.add((P[k], P[k + d]))
elif fam not in ('ties',):
    target = min(5000 - len(edges), rnd.choice([0, N // 2, 2 * N, 5 * N]))
    tries = 0
    while target > 0 and N > 1 and tries < 50 * N + 1000:
        tries += 1
        a, b = sorted(rnd.sample(range(N), 2))
        e = (P[a], P[b])
        if e not in edges: edges.add(e); target -= 1
edges = sorted(edges)[:5000]

# windows
lo, hi = [1] * N, [N] * N
for a in range(N):
    k = pos[a] + 1
    if wmode == 'narrow':
        w = rnd.randint(0, 2)
        lo[a] = max(1, k - rnd.randint(0, w)); hi[a] = min(N, k + rnd.randint(0, w))
    elif rnd.random() < 0.3:
        w = rnd.randint(0, max(1, N // 4))
        lo[a] = max(1, k - rnd.randint(0, w)); hi[a] = min(N, k + rnd.randint(0, w))

# matrices
S = [[0.0] * N for _ in range(N)]; R = [[0.0] * N for _ in range(N)]
for i in range(N):
    for j in range(N):
        if i == j: continue
        if fam == 'riskgain':
            if rnd.random() < 0.5: S[i][j], R[i][j] = rnd.uniform(80, 100), 1.0
            else: S[i][j], R[i][j] = rnd.uniform(0, 5), 0.0
        elif fam == 'ties':
            S[i][j], R[i][j] = 50.0, 0.5
        elif fam == 'sparsegain':
            S[i][j] = rnd.uniform(0.001, 100) if rnd.random() < 1.0 / max(1, N - 1) else 0.0
            R[i][j] = rnd.uniform(0, 1)
        else:
            S[i][j] = rnd.uniform(0, 100) if rnd.random() < 0.3 else rnd.uniform(0, 10)
            R[i][j] = rnd.uniform(0, 1)

def cost(order):
    ctx, c = L0, 0
    for a in order:
        c += W[a] * ctx + PO[a] * O[a]; ctx += O[a]
    return c

if fam in ('riskgain', 'ties', 'sparsegain'):
    B = max(cost(P) * 10, 1)
else:
    B = int(cost(P) * (1 + slack))
B = max(1, min(B, 10**15))
assert cost(P) <= B
out = [f"{N} {L0} {B}"]
for a in range(N): out.append(f"{real(Q[a])} {O[a]} {W[a]} {PO[a]}")
for i in range(N): out.append(" ".join(real(S[i][j]) for j in range(N)))
for i in range(N): out.append(" ".join(real(R[i][j], 1.0) for j in range(N)))
out.append(str(len(edges)))
for u, v in edges: out.append(f"{u+1} {v+1}")
for a in range(N): out.append(f"{lo[a]} {hi[a]}")
sys.stdout.write("\n".join(out) + "\n")
if '--planted' in sys.argv:
    open(sys.argv[sys.argv.index('--planted') + 1], 'w').write(" ".join(str(a + 1) for a in P) + "\n")
