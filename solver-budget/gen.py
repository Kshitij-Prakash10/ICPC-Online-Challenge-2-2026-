#!/usr/bin/env python3
"""Planted-permutation instance generator (Agent 1 / solver-budget).

Every instance is built around a planted permutation P: DAG edges only go forward in P,
every window contains P's position, and B >= Cost(P). So a budget-feasible order exists.

Families:
  cost    near-Smith planted order, edges lock inversions vs Smith, B = Cost(P)*(1+slack)
  collab  planted high-S chain, loose budget
  risk    flat small S, varied R, planted low-risk chain, moderate budget
  mixed   noisy-Smith planted order, planted S chain, random R, B = Cost(P)*(1+slack)
  unlock  "trap": big-output/low-price key jobs gate tiny-output/expensive readers;
          planted runs keys early; B = Cost(P)*(1+slack)

usage: gen.py N FAMILY SEED [--slack X] [--window-frac F] [--window-w K] [--edges M]
"""
import argparse
import math
import random
import sys


def smith_key(o, w, i):
    return (o[i] / w[i], i)


def cost_of(order, L0, o, w, po):
    ctx, c = L0, 0
    for a in order:
        c += w[a] * ctx + po[a] * o[a]
        ctx += o[a]
    return c


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("n", type=int)
    ap.add_argument("family")
    ap.add_argument("seed", type=int)
    ap.add_argument("--slack", type=float, default=None)
    ap.add_argument("--window-frac", type=float, default=None)
    ap.add_argument("--window-w", type=int, default=None)
    ap.add_argument("--edges", type=int, default=None)
    ap.add_argument("--wild", action="store_true",
                    help="windows drawn independently of the planted order (instance may be infeasible; for EDF tests)")
    ap.add_argument("--polish", action="store_true", help="locally optimise the plant's cost before setting B")
    ap.add_argument("--planted", default=None, help="write the planted order (1-based) to this file")
    a = ap.parse_args()
    rnd = random.Random(f"{a.family}-{a.n}-{a.seed}")
    n, fam = a.n, a.family
    base = fam[:-4] if fam.endswith("hard") else fam

    def logu(lo, hi):
        return int(round(math.exp(rnd.uniform(math.log(lo), math.log(hi)))))

    L0 = rnd.choice([1, rnd.randint(1, 1000), rnd.randint(1, 200000)])
    q = [round(rnd.uniform(0, 100), 3) for _ in range(n)]
    if rnd.random() < 0.1:
        q = [0.0] * n  # zero-quality stress
    o = [0 if rnd.random() < 0.05 else logu(1, 50000) for _ in range(n)]
    w = [logu(1, 10000) for _ in range(n)]
    po = [logu(1, 10000) for _ in range(n)]

    keys = []
    if base == "unlock":
        k = max(1, n // 10)
        keys = rnd.sample(range(n), k)
        readers = {}
        others = [i for i in range(n) if i not in keys]
        for kk in keys:
            o[kk] = rnd.randint(20000, 50000)
            w[kk] = rnd.randint(1, 5)
        rd = rnd.sample(others, min(len(others), 2 * k))
        for idx, v in enumerate(rd):
            o[v] = rnd.randint(0, 20)
            w[v] = rnd.randint(5000, 10000)
            readers[v] = keys[idx % k]

    # planted permutation
    if base in ("cost", "mixed", "unlock"):
        P = sorted(range(n), key=lambda i: smith_key(o, w, i))
        swaps = int(n * rnd.uniform(0.05, 0.5))
        for _ in range(swaps):  # local disorder
            i = rnd.randrange(n)
            j = min(n - 1, max(0, i + rnd.randint(-8, 8)))
            P[i], P[j] = P[j], P[i]
        if base == "unlock":
            # keys first, each key followed by its readers, then the rest in planted order
            front = []
            for kk in keys:
                front.append(kk)
                front += [v for v, kx in readers.items() if kx == kk]
            fs = set(front)
            P = front + [x for x in P if x not in fs]
    else:
        P = list(range(n))
        rnd.shuffle(P)
    pos = [0] * n
    for k_, x in enumerate(P):
        pos[x] = k_

    # edges (forward in P)
    E = set()
    m_target = a.edges if a.edges is not None else rnd.choice([0, n // 4, n, 2 * n, min(5000, 6 * n)])
    m_target = min(m_target, 5000, n * (n - 1) // 2)
    if base == "unlock":
        for v, kk in readers.items():
            E.add((kk, v))
    inv = []
    if base in ("cost", "mixed") and n > 1:
        sm = sorted(range(n), key=lambda i: smith_key(o, w, i))
        srank = [0] * n
        for r_, x in enumerate(sm):
            srank[x] = r_
        for _ in range(4 * m_target):
            i = rnd.randrange(n)
            j = min(n - 1, i + rnd.randint(1, 10))
            if i == j:
                continue
            u, v = P[i], P[j]
            if srank[u] > srank[v]:
                inv.append((u, v))
    tries = 0
    while len(E) < m_target and tries < 50 * (m_target + 1) and n > 1:
        tries += 1
        if inv and rnd.random() < 0.6:
            e = inv[rnd.randrange(len(inv))]
        else:
            i = rnd.randrange(n)
            if rnd.random() < 0.7:
                j = i + rnd.randint(1, max(1, n // 20 + 2))
            else:
                j = rnd.randrange(n)
            if j >= n or j == i:
                continue
            if j < i:
                i, j = j, i
            e = (P[i], P[j])
        E.add(e)
    E = sorted(E)

    # windows containing planted positions
    wf = a.window_frac if a.window_frac is not None else rnd.choice([0.0, 0.2, 0.5, 1.0])
    ww = a.window_w if a.window_w is not None else rnd.choice([0, 1, 3, 10, max(1, n // 5)])
    lr = []
    for i in range(n):
        if a.wild:
            x1, x2 = rnd.randrange(n), rnd.randrange(n)
            if rnd.random() < 0.5:
                x2 = min(n - 1, x1 + rnd.randint(0, 2))
            lft, rgt = min(x1, x2), max(x1, x2)
        elif rnd.random() < wf:
            lft = max(0, pos[i] - rnd.randint(0, ww))
            rgt = min(n - 1, pos[i] + rnd.randint(0, ww))
        else:
            lft, rgt = 0, n - 1
        lr.append((lft + 1, rgt + 1))

    # matrices
    S = [[0.0] * n for _ in range(n)]
    R = [[0.0] * n for _ in range(n)]
    for i in range(n):
        for j in range(n):
            if i == j:
                continue
            if base == "collab":
                S[i][j] = rnd.uniform(0, 10)
                R[i][j] = rnd.uniform(0, 0.3)
            elif base == "risk":
                S[i][j] = rnd.uniform(0, 2)
                R[i][j] = rnd.random()
            elif base == "mixed":
                S[i][j] = rnd.uniform(0, 30)
                R[i][j] = rnd.random()
            else:
                S[i][j] = rnd.uniform(0, 20)
                R[i][j] = rnd.uniform(0, 0.5)
    for k_ in range(n - 1):
        u, v = P[k_], P[k_ + 1]
        if base == "collab":
            S[u][v] = rnd.uniform(60, 100)
        elif base == "risk":
            R[u][v] = rnd.uniform(0, 0.05)
        elif base == "mixed":
            S[u][v] = rnd.uniform(30, 80)
            R[u][v] = rnd.uniform(0, 0.2)

    if a.polish or fam.endswith("hard"):
        # adjacent-swap descent of the planted order under its own constraints -> B near a local optimum
        es = set(E)
        P = P[:]
        improved = True
        while improved:
            improved = False
            for k_ in range(n - 1):
                u, v = P[k_], P[k_ + 1]
                if (u, v) in es:
                    continue
                if not (lr[v][0] - 1 <= k_ <= lr[v][1] - 1 and lr[u][0] - 1 <= k_ + 1 <= lr[u][1] - 1):
                    continue
                if o[v] * w[u] < o[u] * w[v]:
                    P[k_], P[k_ + 1] = v, u
                    improved = True
    pc = cost_of(P, L0, o, w, po)
    slack = a.slack
    if slack is None:
        slack = {"cost": 0.0, "unlock": 0.0, "mixed": 0.02, "collab": rnd.uniform(0.5, 3), "risk": rnd.uniform(0.2, 1.0)}.get(base, 0.1)
    B = max(1, min(10**15, int(pc * (1 + slack))))

    out = [f"{n} {L0} {B}"]
    for i in range(n):
        out.append(f"{q[i]:.3f} {o[i]} {w[i]} {po[i]}")
    for i in range(n):
        out.append(" ".join(f"{x:.3f}" for x in S[i]))
    for i in range(n):
        out.append(" ".join(f"{x:.3f}" for x in R[i]))
    out.append(str(len(E)))
    for u, v in E:
        out.append(f"{u + 1} {v + 1}")
    for l_, r_ in lr:
        out.append(f"{l_} {r_}")
    sys.stdout.write("\n".join(out) + "\n")
    if a.planted:
        with open(a.planted, "w") as f:
            f.write(" ".join(str(x + 1) for x in P) + "\n")


if __name__ == "__main__":
    main()
