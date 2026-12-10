#!/usr/bin/env python3
"""Planted-instance generator for Problem A.
usage: gen.py FAMILY N SEED > instance
FAMILY in {cost, collab, risk, mixed, trap, trap2, raw}.
'trap' is cost-tight with Sidney-style chains: a hub with a bad O/p_in ratio must precede
several agents with very good ratios, so ratio-greedy construction is myopic.
'trap2' nests this two levels deep (hub -> sub-hub -> good members).
Planted permutation P; precedence edges only go forward in P; every window contains the
planted position; B >= Cost(P), so every instance except 'raw' is feasible.
'raw' draws a random DAG and random windows without planting (may be structurally infeasible;
used only to test EDF against exhaustive enumeration), with a huge budget."""
import math, random, sys

fam, N, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
rnd = random.Random(f"{fam}:{N}:{seed}")

def real(x, hi=100.0):
    x = min(max(x, 0.0), hi)
    v = round(x, rnd.choice([0, 1, 2, 3]))
    s = f"{v:.3f}".rstrip('0').rstrip('.')
    return s if s else "0"

def lognorm_int(mu, sig, lo, hi):
    return max(lo, min(hi, int(math.exp(rnd.gauss(mu, sig)))))

L0 = rnd.randint(1, 200000) if rnd.random() < 0.5 else rnd.randint(1, 2000)
O = [0 if rnd.random() < 0.05 else lognorm_int(6.5, 1.6, 0, 50000) for _ in range(N)]
Wi = [lognorm_int(4.0, 1.8, 1, 10000) for _ in range(N)]
Po = [lognorm_int(4.0, 1.8, 1, 10000) for _ in range(N)]
Q = [rnd.uniform(0, 100) for _ in range(N)]

# planted order
trap_edges = []
if fam in ('trap', 'trap2'):
    mods, i = [], 0
    while i < N:
        k = min(N - i, rnd.randint(1, 6) if fam == 'trap' else rnd.randint(3, 8)); mods.append(list(range(i, i + k))); i += k
    for m in mods:
        if fam == 'trap2' and len(m) > 2:  # two-level: hub -> sub-hub -> members
            O[m[0]] = lognorm_int(9.0, 0.5, 0, 50000); Wi[m[0]] = lognorm_int(1.0, 0.5, 1, 10000)
            O[m[1]] = lognorm_int(9.0, 0.5, 0, 50000); Wi[m[1]] = lognorm_int(1.0, 0.5, 1, 10000)
            trap_edges.append((m[0], m[1]))
            for x in m[2:]:
                O[x] = lognorm_int(3.0, 1.0, 0, 50000); Wi[x] = lognorm_int(7.5, 1.0, 1, 10000)
                trap_edges.append((m[1], x))
            m[2:] = sorted(m[2:], key=lambda x: O[x] / Wi[x])
        elif len(m) > 1:
            O[m[0]] = lognorm_int(9.5, 0.5, 0, 50000); Wi[m[0]] = lognorm_int(1.0, 0.5, 1, 10000)
            for x in m[1:]:
                O[x] = lognorm_int(3.0, 1.0, 0, 50000); Wi[x] = lognorm_int(7.0, 1.0, 1, 10000)
                trap_edges.append((m[0], x))
            m[1:] = sorted(m[1:], key=lambda x: O[x] / Wi[x])
    mods.sort(key=lambda m: sum(O[x] for x in m) / sum(Wi[x] for x in m))
    P = [x for m in mods for x in m]
elif fam in ('cost', 'mixed'):
    sig = 0.3 if fam == 'cost' else 1.0
    key = [(O[i] / Wi[i]) * math.exp(rnd.gauss(0, sig)) for i in range(N)]
    P = sorted(range(N), key=lambda i: key[i])
else:
    P = list(range(N)); rnd.shuffle(P)
pos = [0] * N
for k, a in enumerate(P): pos[a] = k

def cost(order):
    ctx, c = L0, 0
    for a in order:
        c += Wi[a] * ctx + Po[a] * O[a]; ctx += O[a]
    return c

# matrices
S = [[0.0] * N for _ in range(N)]
R = [[0.0] * N for _ in range(N)]
if fam in ('cost', 'trap', 'trap2'):
    sb, rb = (0, 3), (0, 0.2)
elif fam == 'collab':
    sb, rb = (0, 10), (0, 0.3)
elif fam == 'risk':
    sb, rb = (0, 2), (0.3, 1.0)
else:
    sb, rb = (0, 20), (0, 1.0)
for i in range(N):
    Si, Ri = S[i], R[i]
    for j in range(N):
        if i != j:
            Si[j] = rnd.uniform(*sb); Ri[j] = rnd.uniform(*rb)
for k in range(N - 1):
    a, b = P[k], P[k + 1]
    if fam == 'collab': S[a][b] = rnd.uniform(60, 100)
    elif fam == 'risk': R[a][b] = rnd.uniform(0, 0.05)
    elif fam == 'mixed':
        if rnd.random() < 0.5: S[a][b] = rnd.uniform(30, 90)
        R[a][b] = rnd.uniform(0, 0.2)
extra = {'collab': 0.03, 'risk': 0.03, 'mixed': 0.02}.get(fam, 0)
for _ in range(int(extra * N * N)):
    i, j = rnd.randrange(N), rnd.randrange(N)
    if i == j: continue
    if fam == 'collab': S[i][j] = rnd.uniform(50, 100)
    elif fam == 'risk': R[i][j] = rnd.uniform(0, 0.1)
    else: S[i][j] = rnd.uniform(20, 80)

# DAG and windows
edges = set(trap_edges)
if fam == 'raw':
    lab = list(range(N)); rnd.shuffle(lab)
    for _ in range(rnd.randint(0, 2 * N)):
        x, y = rnd.randrange(N), rnd.randrange(N)
        if x < y: edges.add((lab[x], lab[y]))
    win = []
    for i in range(N):
        if rnd.random() < 0.5:
            l = rnd.randint(1, N); r = rnd.randint(l, N); win.append((l, r))
        else: win.append((1, N))
    B = 10 ** 15
else:
    dens = rnd.choice([0.0, 0.5, 1.5, 4.0]) if fam not in ('trap', 'trap2') else 0.0
    target = min(5000, int(dens * N))
    tries = 0
    while len(edges) < target and tries < 20 * target + 10 and N > 1:
        tries += 1
        p = rnd.randrange(N - 1)
        q = p + 1 + (int(rnd.expovariate(1 / 5)) if rnd.random() < 0.7 else rnd.randrange(N - 1 - p))
        if q < N: edges.add((P[p], P[q]))
    pw = rnd.choice([0.0, 0.2, 0.6]) if fam not in ('trap', 'trap2') else 0.0
    win = []
    for i in range(N):
        if rnd.random() < pw:
            w = rnd.choice([0, 1, 3, 10, N // 4])
            win.append((max(1, pos[i] + 1 - rnd.randint(0, w)), min(N, pos[i] + 1 + rnd.randint(0, w))))
        else: win.append((1, N))
    c = cost(P)
    slack = {'cost': rnd.uniform(0, 0.01), 'trap': rnd.uniform(0, 0.002), 'trap2': rnd.uniform(0, 0.002), 'collab': rnd.uniform(0.5, 2.0),
             'risk': rnd.uniform(0.5, 2.0), 'mixed': rnd.uniform(0.05, 0.3)}[fam]
    B = c + int(c * slack)
edges = list(edges); rnd.shuffle(edges)

out = [f"{N} {L0} {B}"]
for i in range(N): out.append(f"{real(Q[i])} {O[i]} {Wi[i]} {Po[i]}")
for i in range(N): out.append(' '.join(real(x) for x in S[i]))
for i in range(N): out.append(' '.join(real(x, 1.0) for x in R[i]))
out.append(str(len(edges)))
for u, v in edges: out.append(f"{u + 1} {v + 1}")
for l, r in win: out.append(f"{l} {r}")
sys.stdout.write('\n'.join(out) + '\n')
