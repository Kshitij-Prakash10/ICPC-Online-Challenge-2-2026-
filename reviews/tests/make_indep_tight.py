#!/usr/bin/env python3
"""Ultratight instances whose budget comes from a solver that shares no code with solver-merged.

usage: make_indep_tight.py LOCAL_BIN SCORER OUT_DIR GEN:FAMILY:N:SEED ... [--cutoff S]

GEN is `stress` (reviews/tests/gen_stress.py) or `local` (solver-local/gen.py). Each instance is
generated with B = the planted order's cost. B is then lowered in steps (0.1, 0.25, 0.5, 1, 2,
4 % below the planted cost, stopping at the first failure); a step is certified when one long
solver-local run (LOCAL_CUTOFF, default 15 s) prints an order the unmodified scorer accepts.
The instance keeps the lowest certified budget. This removes the bias of budgets set by the
merged solver's own front end (reviews/FINAL_REVIEW.md, P2-4): the certifier is solver-local
(an independent code base), and the generators are not the ones the merged solver was tuned on.
Writes OUT_DIR/<name>_it.in and appends one line per instance to OUT_DIR/budgets.tsv.

The certification is time-limited, so rerunning it can give other budgets. To rebuild the exact
committed set from its budgets (the generators are seeded):
    make_indep_tight.py --rebuild BUDGETS_TSV OUT_DIR
"""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
STEPS = [0.04, 0.02, 0.01, 0.005, 0.0025, 0.001]

def gen(kind, fam, n, seed):
    if kind == "stress":
        cmd = [sys.executable, os.path.join(HERE, "gen_stress.py"), fam, str(n), str(seed)]
    else:
        cmd = [sys.executable, os.path.join(ROOT, "solver-local", "gen.py"), fam, str(n), str(seed)]
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout

def with_budget(text, b):
    head, rest = text.split("\n", 1)
    t = head.split()
    t[2] = str(b)
    return " ".join(t) + "\n" + rest

def certified(local, scorer, path, cutoff):
    env = dict(os.environ, LOCAL_CUTOFF=str(cutoff))
    with open(path) as fin:
        out = subprocess.run([local], stdin=fin, capture_output=True, text=True, env=env, timeout=cutoff + 30).stdout
    op = path + ".out"
    with open(op, "w") as f:
        f.write(out)
    r = subprocess.run([scorer, path, op], capture_output=True, text=True).stdout
    os.remove(op)
    return "valid: yes" in r

def rebuild(tsv, outdir):
    os.makedirs(outdir, exist_ok=True)
    for line in open(tsv):
        name, b0, b, _ = line.rstrip("\n").split("\t")
        kind, fam, n, seed = name.split("_")
        base = gen(kind, fam, int(n[1:]), int(seed[1:]))
        assert int(base.split()[2]) == int(b0), f"{name}: generator output changed"
        with open(os.path.join(outdir, name + "_it.in"), "w") as f:
            f.write(with_budget(base, int(b)))
        print(name, b)

def main():
    args = sys.argv[1:]
    if args and args[0] == "--rebuild":
        rebuild(args[1], args[2]); return
    cutoff = 15.0
    if "--cutoff" in args:
        i = args.index("--cutoff"); cutoff = float(args[i + 1]); del args[i:i + 2]
    local, scorer, outdir, specs = args[0], args[1], args[2], args[3:]
    os.makedirs(outdir, exist_ok=True)
    for spec in specs:
        kind, fam, n, seed = spec.split(":")
        base = gen(kind, fam, int(n), int(seed))
        b0 = int(base.split()[2])
        name = f"{kind}_{fam}_n{n}_s{seed}"
        tmp = os.path.join(outdir, name + ".try.in")
        best, best_step = b0, 0.0
        for st in sorted(STEPS):          # 0.1 % below first, then tighter; stop at the first failure
            b = int(b0 * (1 - st))
            with open(tmp, "w") as f:
                f.write(with_budget(base, b))
            if certified(local, scorer, tmp, cutoff):
                best, best_step = b, st
            else:
                break
        os.remove(tmp)
        with open(os.path.join(outdir, name + "_it.in"), "w") as f:
            f.write(with_budget(base, best))
        with open(os.path.join(outdir, "budgets.tsv"), "a") as f:
            f.write(f"{name}\t{b0}\t{best}\t{best_step * 100:.2f}%\n")
        print(f"{name} planted={b0} certified={best} (-{best_step * 100:.2f}%)", flush=True)

if __name__ == "__main__":
    main()
