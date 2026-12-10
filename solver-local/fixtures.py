#!/usr/bin/env python3
"""Boundary fixtures: solver + unmodified scorer + exhaustive oracle.
usage: fixtures.py BIN_DIR   (BIN_DIR has solver, scorer, brute)"""
import os, subprocess, sys

def inst(n, L0, B, agents, S, R, edges, win):
    t = [f"{n} {L0} {B}"] + [" ".join(map(str, a)) for a in agents]
    t += [" ".join(map(str, r)) for r in S] + [" ".join(map(str, r)) for r in R]
    t += [str(len(edges))] + [f"{a} {b}" for a, b in edges] + [f"{l} {r}" for l, r in win]
    return "\n".join(t) + "\n"

Z = lambda n: [[0] * n for _ in range(n)]
F = {
 # N = 1 with Q = 0 (U = 0, quality defined as 1) and Q > 0
 "n1_q0": inst(1, 5, 10, [(0, 1, 1, 5)], Z(1), Z(1), [], [(1, 1)]),
 "n1_q50": inst(1, 5, 10, [(50, 1, 1, 5)], Z(1), Z(1), [], [(1, 1)]),
 # several agents, Q = 0 and S = 0: every valid order scores exactly 0
 "zero_quality": inst(3, 1, 10**6, [(0, 2, 1, 1)] * 3, Z(3), [[0, .5, .1], [.2, 0, .3], [.9, .4, 0]], [], [(1, 3)] * 3),
 # Cost = B exactly is valid (cost factor e^-1); only one order meets the budget
 "cost_eq_B": inst(3, 1, 301, [(1, 100, 1, 1), (0, 0, 100, 1), (0, 0, 100, 1)], Z(3), Z(3), [], [(1, 3)] * 3),
 # README slack counterexample: [1,1] mandatory first + flexible agent
 "slack_cex": inst(2, 1, 10**6, [(10, 5, 1, 1), (10, 1, 1, 1)], [[0, 0], [100, 0]], Z(2), [], [(1, 1), (1, 2)]),
 # zero outputs and tied Smith ratios, strongly asymmetric S
 "zero_out_ties": inst(4, 3, 10**7, [(5, 0, 3, 1), (5, 0, 7, 1), (5, 4, 2, 1), (5, 2, 1, 1)],
                       [[0, 100, 0, 0], [0, 0, 0, 90], [80, 0, 0, 0], [0, 0, 70, 0]], Z(4), [], [(1, 4)] * 4),
 # unique legal schedule (chain + fixed last)
 "unique": inst(4, 1, 10**9, [(1, 1, 1, 1)] * 4, Z(4), Z(4), [(1, 2), (2, 3), (3, 4)], [(1, 4), (1, 4), (1, 4), (4, 4)]),
}
bindir = sys.argv[1]
bad = 0
for name, text in F.items():
    p = os.path.join(bindir, f"fx_{name}.in"); o = p[:-3] + ".out"
    open(p, "w").write(text)
    subprocess.run([os.path.join(bindir, "solver")], stdin=open(p), stdout=open(o, "w"),
                   env=dict(os.environ, LOCAL_CUTOFF="0.05"), check=True)
    sc = subprocess.run([os.path.join(bindir, "scorer"), p, o], capture_output=True, text=True).stdout
    br = subprocess.run([os.path.join(bindir, "brute")], stdin=open(p), capture_output=True, text=True).stdout.split()
    pts = float(sc.split("points:")[1].split()[0])
    ok = "valid: yes" in sc and abs(pts - float(br[2])) <= 1e-9
    bad += not ok
    print(f"{name:14s} {'OK ' if ok else 'BAD'} solver_points={pts:.10f} oracle_best={br[2]} out={open(o).read().strip()} "
          + " ".join(l for l in sc.splitlines() if l.startswith(("valid", "cost"))))
sys.exit(1 if bad else 0)
