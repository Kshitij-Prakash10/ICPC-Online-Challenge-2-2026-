#!/usr/bin/env python3
"""Write the tester's edge-case instances into DIR.  usage: gen_edge.py DIR"""
import os, random, sys
D = sys.argv[1]; os.makedirs(D, exist_ok=True)
rnd = random.Random(12345)

def cost(order, L0, O, W, PO):
    c, ctx = 0, L0
    for a in order: c += W[a] * ctx + PO[a] * O[a]; ctx += O[a]
    return c

def write(name, N, L0, B, agents, S, R, edges, win, fmt=None):
    lines = [f"{N} {L0} {B}"] + [" ".join(map(str, a)) for a in agents]
    lines += [" ".join(map(str, r)) for r in S] + [" ".join(map(str, r)) for r in R]
    lines += [str(len(edges))] + [f"{u} {v}" for u, v in edges] + [f"{l} {r}" for l, r in win]
    open(os.path.join(D, name + '.in'), 'w').write("\n".join(lines) + "\n")

def zeros(N, v="0"): return [[("0" if i == j else v) for j in range(N)] for i in range(N)]
def randm(N, hi, dec=3):
    return [[("0" if i == j else f"{rnd.uniform(0, hi):.{dec}f}") for j in range(N)] for i in range(N)]

# N=1 variants
write('n1_q0', 1, 1, 1, [("0", 0, 1, 1)], [["0"]], [["0"]], [], [(1, 1)])
write('n1_q50_costB', 1, 7, 7 * 3 + 2 * 5, [("50.5", 5, 3, 2)], [["0"]], [["0"]], [], [(1, 1)])
write('n1_maxB', 1, 200000, 10**15, [("100", 50000, 10000, 10000)], [["0"]], [["0"]], [], [(1, 1)])
# N=2
write('n2_forced', 2, 5, 10**15, [("1", 3, 2, 2), ("2", 4, 3, 1)], [["0", "100"], ["50", "0"]], [["0", "1"], ["0", "0"]], [(2, 1)], [(1, 2), (1, 2)])
write('n2_budget_forces', 2, 1, 2003, [("0", 1000, 1, 1), ("0", 1, 1000, 1)], zeros(2), zeros(2), [], [(1, 2), (1, 2)])

N = 500
def agents_rand(N):
    return [(f"{rnd.uniform(0,100):.3f}", rnd.randint(0, 50000), rnd.randint(1, 10000), rnd.randint(1, 10000)) for _ in range(N)]
# unique schedule: all windows fixed, consistent chain edges, B = cost exactly
P = list(range(N)); rnd.shuffle(P)
ag = agents_rand(N); O = [a[1] for a in ag]; W = [a[2] for a in ag]; PO = [a[3] for a in ag]
L0 = 200000
win = [None] * N
for k, a in enumerate(P): win[a] = (k + 1, k + 1)
edges = [(P[k] + 1, P[k + 1] + 1) for k in range(N - 1)]
write('fixed_n500_costB', N, L0, cost(P, L0, O, W, PO), ag, randm(N, 100), randm(N, 1), edges, win)
# M=0, all windows [1,N], huge budget
write('free_n500_B1e15', N, L0, 10**15, ag, randm(N, 100), randm(N, 1), [], [(1, N)] * N)
# dense DAG: near-chain + random forward edges, M = 5000
P = list(range(N)); rnd.shuffle(P)
es = set((P[k], P[k + 1]) for k in range(N - 1))
while len(es) < 5000:
    a, b = sorted(rnd.sample(range(N), 2)); es.add((P[a], P[b]))
es = sorted(es)
write('dense_m5000_n500', N, L0, 10**15, ag, randm(N, 100), randm(N, 1), [(u + 1, v + 1) for u, v in es], [(1, N)] * N)
# dense with planted-cost budget
write('dense_m5000_n500_costP', N, L0, cost(P, L0, O, W, PO), ag, randm(N, 100), randm(N, 1), [(u + 1, v + 1) for u, v in es], [(1, N)] * N)
# zero outputs everywhere
agz = [(a[0], 0, a[2], a[3]) for a in ag]
cz = cost(list(range(N)), L0, [0] * N, W, PO)
write('zero_outputs_n500_costB', N, L0, cz, agz, randm(N, 100), randm(N, 1), [], [(1, N)] * N)
# identical agents: all orders same cost and score; B = cost
agi = [("50", 100, 10, 10)] * N
ci = cost(list(range(N)), 1000, [100] * N, [10] * N, [10] * N)
write('ties_n500_costB', N, 1000, ci, agi, zeros(N, "50"), zeros(N, "0.5"), [], [(1, N)] * N)
# equal Smith ratios but different matrices
agr = [(f"{rnd.uniform(0,100):.1f}", 2 * k, k, rnd.randint(1, 10000)) for k in [rnd.randint(1, 5000) for _ in range(N)]]
write('equal_ratio_n500', N, 5000, 10**15, agr, randm(N, 100, 2), randm(N, 1, 2), [], [(1, N)] * N)
# maximum cost: every parameter at its maximum, B = exact (order-independent) cost
agm = [("100", 50000, 10000, 10000)] * N
cm = cost(list(range(N)), 200000, [50000] * N, [10000] * N, [10000] * N)
write('maxcost_n500_costB', N, 200000, cm, agm, zeros(N, "100"), zeros(N, "1"), [], [(1, N)] * N)
write('maxcost_n500_B1e15', N, 200000, 10**15, agm, zeros(N, "100.000"), zeros(N, "1.000"), [], [(1, N)] * N)
# Q+G = 0 (Q all 0, S all 0), N > 1
agq = [("0", a[1], a[2], a[3]) for a in ag]
write('qg0_n500', N, L0, 10**15, agq, zeros(N), randm(N, 1), [], [(1, N)] * N)
write('qg0_n5', 5, 10, 10**15, agq[:5], zeros(5), randm(5, 1), [], [(1, 5)] * 5)
# S and R all zero
write('sr0_n500', N, L0, 10**15, ag, zeros(N), zeros(N), [], [(1, N)] * N)
# number formats: integers, 1 decimal, 3 decimals, padded zeros
fm = ["100", "0.5", "7.125", "100.000", "000", "007.1", "99.99", "0"]
agf = [(fm[i % len(fm)], a[1], a[2], a[3]) for i, a in enumerate(ag[:60])]
Sf = [[("0" if i == j else fm[(i * 7 + j) % len(fm)]) for j in range(60)] for i in range(60)]
Rf = [[("0" if i == j else ["1", "0.5", "0.125", "1.000", "000.001", "0"][(i + j) % 6]) for j in range(60)] for i in range(60)]
write('formats_n60', 60, 100, 10**15, agf, Sf, Rf, [], [(1, 60)] * 60)
print("ok")
