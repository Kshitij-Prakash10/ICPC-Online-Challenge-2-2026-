#!/usr/bin/env python3
"""Planted-permutation instance generator (feasibility guaranteed).

usage: gen.py FAMILY N SEED [PLANTED_OUT] > instance.in
FAMILY in: cost | gain | risk | mixed
A permutation pi* is planted; precedence edges only go forward in pi*,
every window contains pi*'s position and B >= Cost(pi*).
Seed-dependent knobs: DAG density class, window class, budget slack.
"""
import random, sys


def fmt(v):  # integer thousandths -> valid real token (<= 3 decimals)
    if v % 1000 == 0:
        return str(v // 1000)
    return "%d.%03d" % (v // 1000, v % 1000)


def cost_of(order, L0, o, w, pout):
    ctx, c = L0, 0
    for a in order:
        c += w[a] * ctx + pout[a] * o[a]
        ctx += o[a]
    return c


def main():
    fam, n, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    rng = random.Random(seed * 1000003 + n * 7919 + {"cost": 1, "gain": 2, "risk": 3, "mixed": 4}[fam])
    L0 = rng.randint(1, 200000)
    o = [0 if rng.random() < 0.05 else rng.randint(1, 50000) for _ in range(n)]
    w = [rng.randint(1, 10000) for _ in range(n)]
    pout = [rng.randint(1, 10000) for _ in range(n)]
    Q = [rng.randint(0, 100000) for _ in range(n)]

    # planted order
    if fam in ("cost", "mixed"):
        planted = sorted(range(n), key=lambda a: (o[a] / w[a], a))  # Smith order
        swaps = {"cost": max(1, n // 10), "mixed": n // 3}[fam]
        for _ in range(swaps):  # local perturbation
            i = rng.randrange(n)
            j = min(n - 1, i + rng.randint(1, 6))
            planted[i], planted[j] = planted[j], planted[i]
    else:
        planted = list(range(n))
        rng.shuffle(planted)
    ppos = [0] * n
    for k, a in enumerate(planted):
        ppos[a] = k
    nxt = {planted[k]: planted[k + 1] for k in range(n - 1)}

    # matrices (thousandths)
    S = [[0] * n for _ in range(n)]
    R = [[0] * n for _ in range(n)]
    for i in range(n):
        Si, Ri = S[i], R[i]
        for j in range(n):
            if i == j:
                continue
            if fam == "cost":
                Si[j] = rng.randint(0, 20000); Ri[j] = rng.randint(0, 300)
            elif fam == "gain":
                Si[j] = rng.randint(0, 30000) if rng.random() < 0.7 else rng.randint(0, 100000)
                Ri[j] = rng.randint(0, 200)
            elif fam == "risk":
                Si[j] = rng.randint(0, 10000); Ri[j] = rng.randint(600, 1000)
            else:
                Si[j] = rng.randint(0, 100000); Ri[j] = rng.randint(0, 1000)
        if i in nxt:  # planted path is good
            j = nxt[i]
            if fam == "gain":
                Si[j] = rng.randint(80000, 100000)
            elif fam == "risk":
                Ri[j] = rng.randint(0, 100)
            elif fam == "mixed":
                Si[j] = rng.randint(50000, 100000); Ri[j] = rng.randint(0, 300)

    # precedence DAG (forward in planted order)
    dcls = seed % 4
    target = [0, n, 3 * n, 5000][dcls]
    target = min(target, n * (n - 1) // 2, 5000)
    edges = set()
    tries = 0
    while len(edges) < target and tries < 50 * target + 100:
        tries += 1
        a = rng.randrange(n)
        if rng.random() < 0.5:
            b = a + rng.randint(1, 10)
        else:
            b = rng.randrange(n)
        if b >= n or b == a:
            continue
        lo, hi = min(a, b), max(a, b)
        edges.add((planted[lo], planted[hi]))
    edges = sorted(edges)
    rng.shuffle(edges)

    # windows
    wcls = (seed // 4) % 3
    win = []
    for a in range(n):
        p = ppos[a]
        x = rng.random()
        if wcls == 0 or x > [0, 0.3, 0.7][wcls]:
            win.append((1, n))
        elif rng.random() < 0.07:
            win.append((p + 1, p + 1))
        else:
            width = rng.randint(0, 20 if wcls == 1 else 5)
            lo = max(1, p + 1 - rng.randint(0, width))
            hi = min(n, p + 1 + rng.randint(0, width))
            win.append((lo, hi))

    pc = cost_of(planted, L0, o, w, pout)
    slack = {"cost": 0.0, "gain": 0.5, "risk": 1.0, "mixed": 0.05}[fam]
    if fam == "cost" and seed % 2 == 1:
        slack = 0.002
    B = max(pc, int(pc * (1 + slack)))

    out = ["%d %d %d" % (n, L0, B)]
    for a in range(n):
        out.append("%s %d %d %d" % (fmt(Q[a]), o[a], w[a], pout[a]))
    for i in range(n):
        out.append(" ".join(fmt(v) for v in S[i]))
    for i in range(n):
        out.append(" ".join(fmt(v) for v in R[i]))
    out.append(str(len(edges)))
    out.extend("%d %d" % (a + 1, b + 1) for a, b in edges)
    out.extend("%d %d" % lr for lr in win)
    sys.stdout.write("\n".join(out) + "\n")
    if len(sys.argv) > 4:  # optional: write the planted order (certificate)
        with open(sys.argv[4], "w") as f:
            f.write(" ".join(str(a + 1) for a in planted) + "\n")


if __name__ == "__main__":
    main()
