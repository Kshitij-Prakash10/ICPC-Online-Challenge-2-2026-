#!/usr/bin/env python3
"""Correctness tests for solver-budget against exhaustive oracles.

Parts (run sequentially, one solver process at a time):
  A. samples       both README examples through the unmodified scorer
  B. selftest      N<=8: EDF vs exhaustive structural feasibility on every prefix,
                   admissible bound vs true cheapest completion of every completable prefix,
                   leaf bound == exact cost, slack filter never rejects a completable choice.
                   Includes --wild instances (windows independent of the plant, may be infeasible).
  C. small-opt     N<=9: solver output vs oracle (feasibility, points <= optimum, gap) with the
                   heuristic path (SB_NOEXACT=1) and with the default exact path.
  D. tight         10<=N<=20: budget rewritten to the EXACT minimum cost (subset DP); per mode,
                   does the solver find a budget-feasible order, and how fast.
  E. movetest      randomised move-delta check vs full re-evaluation on mid-size instances.

usage: tests.py --bin SOLVER --scorer SCORER --oracle ORACLE --work DIR [--quick]
"""
import argparse
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
FAMS = ["cost", "collab", "risk", "mixed", "unlock"]


def gen(path, n, fam, seed, extra=()):
    if not os.path.exists(path):
        with open(path, "w") as f:
            subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), str(n), fam, str(seed), *extra], stdout=f, check=True)


def run(binp, inst, env_extra, outp):
    env = dict(os.environ, SB_LOG="1", **env_extra)
    t0 = time.perf_counter()
    with open(inst, "rb") as fi, open(outp, "wb") as fo:
        p = subprocess.run([binp], stdin=fi, stdout=fo, stderr=subprocess.PIPE, env=env)
    return p.stderr.decode(errors="replace"), time.perf_counter() - t0


def score(scorer, inst, outp):
    r = subprocess.run([scorer, inst, outp], capture_output=True, text=True)
    m = re.search(r"points: ([0-9.]+)", r.stdout)
    return ("valid: yes" in r.stdout), float(m.group(1)) if m else 0.0, r.stdout


def oracle(orc, inst):
    r = subprocess.run([orc, inst], capture_output=True, text=True, check=True)
    f, mc, bp = r.stdout.split()
    return int(f), int(mc), float(bp)


def set_budget(src, dst, B):
    with open(src) as f:
        txt = f.read()
    first, rest = txt.split("\n", 1)
    n, L0, _ = first.split()
    with open(dst, "w") as f:
        f.write(f"{n} {L0} {B}\n{rest}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--scorer", required=True)
    ap.add_argument("--oracle", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--quick", action="store_true")
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    W = a.work
    fails = []

    # A. samples
    print("== A. samples")
    for i, exp in ((1, "14.0714859355"), (2, "0.1836316438")):
        inst = os.path.join(HERE, "tests", f"sample{i}.in")
        outp = os.path.join(W, f"sample{i}.out")
        run(a.bin, inst, {"SB_TIME": "0.5"}, outp)
        v, p, txt = score(a.scorer, inst, outp)
        ok = v and f"{p:.10f}" == exp
        print(f"sample{i}: valid={v} points={p:.10f} expected={exp} {'OK' if ok else 'FAIL'}")
        if not ok:
            fails.append(f"sample{i}")

    import glob
    for inst in sorted(glob.glob(os.path.join(HERE, "tests", "edge_*.in"))):
        for env in ({"SB_TIME": "0.3"}, {"SB_TIME": "0.3", "SB_NOEXACT": "1"}):
            outp = os.path.join(W, os.path.basename(inst) + ".out")
            run(a.bin, inst, env, outp)
            v, p, _ = score(a.scorer, inst, outp)
            print(f"{os.path.basename(inst)} {'noexact' if 'SB_NOEXACT' in env else 'default'}: valid={v} points={p:.10f}")
            if not v:
                fails.append(os.path.basename(inst))

    # B. selftest
    print("== B. selftest (exhaustive EDF / bound / filter checks)")
    seeds = range(1, 4 if a.quick else 13)
    tot = dict(inst=0, edf_mismatch=0, prefixes=0, bound_viol=0, leaf_mismatch=0, filter_viol=0, infeasible=0, tighten_infeasible=0)
    ratios = []
    for n in range(2, 9):
        for fam in FAMS:
            for seed in seeds:
                for wild in (False, True):
                    tag = f"st_{fam}_n{n}_s{seed}{'_wild' if wild else ''}"
                    inst = os.path.join(W, tag + ".in")
                    gen(inst, n, fam, seed, ["--wild"] if wild else [])
                    err, _ = run(a.bin, inst, {"SB_SELFTEST": "1", "SB_TIME": "0.05"}, os.path.join(W, tag + ".out"))
                    tot["inst"] += 1
                    if "structure_infeasible" in err:
                        f, _, _ = oracle(a.oracle, inst)
                        tot["tighten_infeasible"] += 1
                        if f:
                            tot["edf_mismatch"] += 1
                            fails.append(tag + " tightening declared infeasible but oracle feasible")
                        continue
                    m = re.search(r"SELFTEST N=\d+ feasible=(\d) edf_mismatch=(\d+) prefixes=(\d+) bound_viol=(\d+) "
                                  r"leaf_mismatch=(\d+) filter_viol=(\d+) mean_bound_ratio=([0-9.]+)", err)
                    if not m:
                        fails.append(tag + " no selftest line")
                        continue
                    feas, em, pf, bv, lm, fv, rt = m.groups()
                    tot["infeasible"] += feas == "0"
                    tot["edf_mismatch"] += int(em)
                    tot["prefixes"] += int(pf)
                    tot["bound_viol"] += int(bv)
                    tot["leaf_mismatch"] += int(lm)
                    tot["filter_viol"] += int(fv)
                    ratios.append(float(rt))
                    if int(em) or int(bv) or int(lm) or int(fv):
                        fails.append(tag + " selftest violation")
    print(tot, f"mean variable-cost bound/true ratio over instances={sum(ratios)/max(1,len(ratios)):.4f}")

    # C. small optimum
    print("== C. small instances vs exhaustive oracle")
    seeds = range(1, 3 if a.quick else 9)
    for label, env in (("heuristic", {"SB_NOEXACT": "1", "SB_TIME": "0.3"}), ("default", {"SB_TIME": "0.3"})):
        cnt = feas_ok = infeas_bad = opt = 0
        gaps = []
        for n in range(2, 10):
            for fam in FAMS:
                for seed in seeds:
                    tag = f"opt_{fam}_n{n}_s{seed}"
                    inst = os.path.join(W, tag + ".in")
                    gen(inst, n, fam, seed)
                    outp = os.path.join(W, f"{tag}.{label}.out")
                    run(a.bin, inst, env, outp)
                    v, p, _ = score(a.scorer, inst, outp)
                    f, mc, bp = oracle(a.oracle, inst)
                    cnt += 1
                    if v:
                        feas_ok += 1
                    elif f and mc <= int(open(inst).read().split()[2]):
                        infeas_bad += 1
                        fails.append(f"{tag} {label}: invalid but oracle feasible")
                    if p > bp + 1e-6:
                        fails.append(f"{tag} {label}: points {p} exceed oracle optimum {bp}")
                    if abs(p - bp) <= 1e-6 * max(1, bp):
                        opt += 1
                    elif bp > 0:
                        gaps.append((bp - p) / bp)
        gaps.sort()
        print(f"{label}: cases={cnt} valid={feas_ok} invalid_but_feasible={infeas_bad} optimal={opt} "
              f"mean_rel_gap_nonopt={sum(gaps)/max(1,len(gaps)):.4f} max_rel_gap={gaps[-1] if gaps else 0:.4f}")

    # D. tight budgets (B = exact min cost)
    print("== D. tight budget = exact minimum cost (N=10..20)")
    seeds = range(1, 3 if a.quick else 6)
    modes = ["edf", "greedy", "beam", "repair", "full"]
    stats = {m: [0, 0, []] for m in modes}
    for n in (10, 12, 14, 16, 18, 20):
        for fam in FAMS:
            for seed in seeds:
                tag = f"tight_{fam}_n{n}_s{seed}"
                base = os.path.join(W, tag + ".base.in")
                gen(base, n, fam, seed)
                f, mc, _ = oracle(a.oracle, base)
                inst = os.path.join(W, tag + ".in")
                set_budget(base, inst, mc)
                for m in modes:
                    outp = os.path.join(W, f"{tag}.{m}.out")
                    err, wall = run(a.bin, inst, {"SB_MODE": m, "SB_TIME": "1.0", "SB_NOIMPROVE": "1"}, outp)
                    v, p, _ = score(a.scorer, inst, outp)
                    ff = re.search(r"first_feasible_t=(\S+)", err)
                    stats[m][0] += 1
                    if v:
                        stats[m][1] += 1
                        stats[m][2].append(float(ff.group(1)))
    for m in modes:
        c, ok, t = stats[m]
        t.sort()
        print(f"mode={m:7s} cases={c} feasible={ok} ({100*ok/c:.1f}%) ff_median={t[len(t)//2] if t else float('nan'):.4f}s "
              f"ff_max={t[-1] if t else float('nan'):.4f}s")

    # E. move test
    print("== E. move-delta test")
    for fam in FAMS:
        for n in (30, 120):
            inst = os.path.join(W, f"mv_{fam}_n{n}.in")
            gen(inst, n, fam, 7)
            err, _ = run(a.bin, inst, {"SB_MOVETEST": "400", "SB_TIME": "0.2"}, os.path.join(W, "mv.out"))
            m = re.search(r"MOVETEST .*", err)
            print(fam, n, m.group(0) if m else "missing")
            if not m or "bad=0 " not in m.group(0):
                fails.append(f"movetest {fam} {n}")

    print("\nFAILURES:", len(fails))
    for f in fails[:50]:
        print("  ", f)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
