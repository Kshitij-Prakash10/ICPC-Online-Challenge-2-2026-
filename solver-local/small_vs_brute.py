#!/usr/bin/env python3
"""Compare the solver with the exhaustive oracle on small planted instances.

usage: small_vs_brute.py BIN_DIR [SEEDS_PER_CELL=5] [CUTOFF=0.05]
BIN_DIR must contain: solver, scorer (unmodified files/local_scorer.cpp), brute.
Runs one solver process at a time. Validity is recorded separately from points.
"""
import os, subprocess, sys, time

here = os.path.dirname(os.path.abspath(__file__))
bindir = sys.argv[1]
seeds = int(sys.argv[2]) if len(sys.argv) > 2 else 5
cutoff = sys.argv[3] if len(sys.argv) > 3 else "0.05"
tmp = os.path.join(bindir, "small_tmp")
os.makedirs(tmp, exist_ok=True)
env = dict(os.environ, LOCAL_CUTOFF=cutoff)
tot = valid = opt = nofeas = 0
worst = (0.0, None)
for fam in ("cost", "gain", "risk", "mixed"):
    for n in range(2, 10):
        for seed in range(seeds):
            inst = os.path.join(tmp, "i.in")
            with open(inst, "w") as f:
                subprocess.run([sys.executable, os.path.join(here, "gen.py"), fam, str(n), str(seed)], stdout=f, check=True)
            b = subprocess.run([os.path.join(bindir, "brute")], stdin=open(inst), capture_output=True, text=True).stdout.split()
            bstruct, bcount, bbest = int(b[0]), int(b[1]), float(b[2])
            out = os.path.join(tmp, "o.out")
            with open(out, "w") as f:
                subprocess.run([os.path.join(bindir, "solver")], stdin=open(inst), stdout=f, env=env, check=True)
            sc = subprocess.run([os.path.join(bindir, "scorer"), inst, out], capture_output=True, text=True).stdout
            tot += 1
            ok = "valid: yes" in sc
            pts = float(sc.split("points:")[1].split()[0])
            if not bcount:
                nofeas += 1
            if ok:
                valid += 1
            gap = bbest - pts
            if gap <= 1e-9 * max(1.0, bbest):
                opt += 1
            elif gap > worst[0]:
                worst = (gap, (fam, n, seed, pts, bbest))
            if not ok:
                print("INVALID", fam, n, seed, sc.strip().replace("\n", " | "))
print(f"cases={tot} valid={valid} optimal={opt} oracle_infeasible={nofeas} worst_gap={worst[0]:.10f} at {worst[1]}")
