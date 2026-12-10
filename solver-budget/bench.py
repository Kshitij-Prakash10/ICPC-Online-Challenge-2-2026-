#!/usr/bin/env python3
"""Sequential benchmark harness for solver-budget.

Generates instances with gen.py (cached), runs the solver once per (instance, mode)
strictly one process at a time, scores every output with an UNMODIFIED copy of
files/local_scorer.cpp, and records validity, points, time to first budget-feasible
order (from the solver's SB_LOG stderr line), full-process wall time and peak RSS.

usage:
  bench.py --bin SOLVER --scorer SCORER --work DIR [--families cost,unlock,...]
           [--ns 50,200,500] [--seeds 1-5] [--modes edf,greedy,full] [--time 4.4]
           [--noimprove] [--csv out.csv] [--gen-args "--slack 0"]
"""
import argparse
import csv
import os
import re
import statistics
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def parse_range(s):
    out = []
    for part in s.split(","):
        if "-" in part:
            a, b = part.split("-")
            out += list(range(int(a), int(b) + 1))
        elif part:
            out.append(int(part))
    return out


def run_solver(binp, inst, env, outf):
    errf = outf + ".err"
    with open(inst, "rb") as fi, open(outf, "wb") as fo, open(errf, "wb") as fe:
        t0 = time.perf_counter()
        p = subprocess.Popen([binp], stdin=fi, stdout=fo, stderr=fe, env=env)
        _, status, ru = os.wait4(p.pid, 0)
        wall = time.perf_counter() - t0
        p.returncode = os.waitstatus_to_exitcode(status)
    with open(errf, "r", errors="replace") as f:
        err = f.read()
    return err, wall, p.returncode, ru.ru_maxrss  # ru_maxrss in KB on Linux


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True)
    ap.add_argument("--scorer", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--families", default="cost,unlock,mixed,collab,risk")
    ap.add_argument("--ns", default="20,100,300,500")
    ap.add_argument("--seeds", default="1-3")
    ap.add_argument("--modes", default="edf,greedy,full")
    ap.add_argument("--time", default="4.4")
    ap.add_argument("--noimprove", action="store_true")
    ap.add_argument("--csv", default=None)
    ap.add_argument("--gen-args", default="")
    ap.add_argument("--instances", nargs="*", default=None, help="use these instance files instead of generating")
    a = ap.parse_args()
    os.makedirs(a.work, exist_ok=True)
    rows = []
    jobs = []
    if a.instances:
        for inst in a.instances:
            tag = os.path.basename(inst)[:-3]
            fam = tag.split("_")[0]
            n = int(re.search(r"_n(\d+)", tag).group(1)) if re.search(r"_n(\d+)", tag) else 0
            seed = int(re.search(r"_s(\d+)", tag).group(1)) if re.search(r"_s(\d+)", tag) else 1
            jobs.append((fam, n, seed, tag, inst))
        a.families = ",".join(sorted(set(j[0] for j in jobs)))
    else:
        for fam in a.families.split(","):
            for n in parse_range(a.ns):
                for seed in parse_range(a.seeds):
                    tag = f"{fam}_n{n}_s{seed}" + (("_" + re.sub(r"[^A-Za-z0-9.]+", "", a.gen_args)) if a.gen_args else "")
                    inst = os.path.join(a.work, tag + ".in")
                    if not os.path.exists(inst):
                        with open(inst, "w") as f:
                            subprocess.run([sys.executable, os.path.join(HERE, "gen.py"), str(n), fam, str(seed)] + a.gen_args.split(),
                                           stdout=f, check=True)
                    jobs.append((fam, n, seed, tag, inst))
    for fam, n, seed, tag, inst in jobs:
        for mode in a.modes.split(","):
            env = dict(os.environ, SB_MODE=mode, SB_TIME=a.time, SB_LOG="1", SB_SEED=str(seed))
            if a.noimprove:
                env["SB_NOIMPROVE"] = "1"
            outf = os.path.join(a.work, f"{tag}.{mode}.out")
            err, wall, rc, rss = run_solver(a.bin, inst, env, outf)
            sc = subprocess.run([a.scorer, inst, outf], capture_output=True, text=True)
            valid = "valid: yes" in sc.stdout
            pm = re.search(r"points: ([0-9.]+)", sc.stdout)
            reason = re.search(r"reason: (.*)", sc.stdout)
            m = re.search(r"SB .*", err)
            kv = dict(re.findall(r"(\w+)=(\S+)", m.group(0))) if m else {}
            row = dict(family=fam, n=n, seed=seed, mode=mode, rc=rc, valid=int(valid),
                       points=float(pm.group(1)) if pm else 0.0,
                       reason=reason.group(1) if reason else "",
                       first_feasible_t=float(kv.get("first_feasible_t", -1)),
                       src=kv.get("src", ""), wall=round(wall, 4), maxrss_kb=rss,
                       edf_cost=kv.get("edf_cost", ""), cheapest=kv.get("cheapest_struct", ""),
                       budget=kv.get("budget", ""))
            rows.append(row)
            print(f"{tag:28s} {mode:7s} valid={row['valid']} pts={row['points']:9.4f} "
                  f"ff={row['first_feasible_t']:7.4f} src={row['src']:22s} wall={wall:6.3f} {row['reason']}",
                  flush=True)
    if a.csv:
        with open(a.csv, "w", newline="") as f:
            wtr = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
            wtr.writeheader()
            wtr.writerows(rows)
    print("\nSUMMARY (timing on a shared 4-CPU machine, runs strictly sequential)")
    for mode in a.modes.split(","):
        rs = [r for r in rows if r["mode"] == mode]
        if not rs:
            continue
        ff = sorted(r["first_feasible_t"] for r in rs if r["valid"])
        walls = sorted(r["wall"] for r in rs)
        p95 = lambda v: v[min(len(v) - 1, int(0.95 * len(v)))] if v else float("nan")
        print(f"mode={mode:7s} cases={len(rs)} valid={sum(r['valid'] for r in rs)} "
              f"points={sum(r['points'] for r in rs):.3f} "
              f"ff_median={statistics.median(ff) if ff else float('nan'):.4f} ff_p95={p95(ff):.4f} ff_max={ff[-1] if ff else float('nan'):.4f} "
              f"wall_max={walls[-1]:.3f} rss_max_kb={max(r['maxrss_kb'] for r in rs)}")
        for fam in a.families.split(","):
            fr = [r for r in rs if r["family"] == fam]
            if fr:
                print(f"    {fam:7s} valid {sum(r['valid'] for r in fr)}/{len(fr)} points {sum(r['points'] for r in fr):.3f}")


if __name__ == "__main__":
    main()
