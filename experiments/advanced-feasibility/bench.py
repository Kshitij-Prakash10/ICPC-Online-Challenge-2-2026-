#!/usr/bin/env python3
"""Parallel benchmark runner: every output is validated by the unmodified reference scorer.

usage: bench.py --bin SOLVER --scorer SCORER --label L [--seeds 1,2,3] [--jobs 3]
                [--env K=V ...] [--timeout 10] --out CSV FILES...

Each (instance, seed) runs once with MERGED_SEED=seed and MERGED_LOG=1. CSV columns:
label,instance,seed,valid,points,cost,budget,excess_pct,wall_s,first_feasible_t,src,fb_end,rc,reason
excess_pct = 100 * (cost - budget) / budget (negative = under budget).
first_feasible_t / src / fb_end come from the solver's MERGED log line (-1 / none if absent).
"""
import argparse, concurrent.futures as cf, os, re, subprocess, tempfile, time

ap = argparse.ArgumentParser()
ap.add_argument('--bin', required=True); ap.add_argument('--scorer', required=True)
ap.add_argument('--label', required=True); ap.add_argument('--seeds', default='1')
ap.add_argument('--jobs', type=int, default=3); ap.add_argument('--env', action='append', default=[])
ap.add_argument('--timeout', type=float, default=10.0); ap.add_argument('--out', required=True)
ap.add_argument('files', nargs='+')
A = ap.parse_args()
seeds = [int(s) for s in A.seeds.split(',')]
tmpd = tempfile.mkdtemp(prefix='afbench_')
base_env = dict(os.environ)
for kv in A.env: k, v = kv.split('=', 1); base_env[k] = v

def raw_cost(inst, outp):
    """Token cost of the printed order (structure not checked); budget from the header."""
    try:
        with open(inst) as fh:
            n, L0, B = fh.readline().split(); n = int(n); L0 = int(L0)
            rows = [fh.readline().split() for _ in range(n)]
        order = [int(x) - 1 for x in open(outp).read().split()]
        if len(order) != n: return '0', B
        ctx, c = L0, 0
        for a in order:
            o, w, po = int(rows[a][1]), int(rows[a][2]), int(rows[a][3])
            c += w * ctx + po * o; ctx += o
        return str(c), B
    except Exception:
        return '0', '1'

def one(job):
    f, seed = job
    env = dict(base_env, MERGED_SEED=str(seed), MERGED_LOG='1')
    tag = f"{os.path.basename(f)}.{seed}"
    outp = os.path.join(tmpd, tag + '.out')
    with open(f, 'rb') as fi, open(outp, 'wb') as fo:
        t0 = time.perf_counter()
        try:
            p = subprocess.run([A.bin], stdin=fi, stdout=fo, stderr=subprocess.PIPE, env=env, timeout=A.timeout)
            rc, err = p.returncode, p.stderr.decode(errors='replace')
        except subprocess.TimeoutExpired:
            rc, err = -999, ''
        wall = time.perf_counter() - t0
    r = subprocess.run([A.scorer, f, outp], capture_output=True, text=True).stdout
    d = dict(l.split(': ', 1) for l in r.splitlines() if ': ' in l)
    if 'cost' in d:
        cost, bud = (d['cost'].split(' / ') + ['1'])[:2]
    else:  # the scorer prints no cost for a rejected order: recompute it (needs only header + agent rows)
        cost, bud = raw_cost(f, outp)
    os.remove(outp)
    try: exc = 100.0 * (int(cost) - int(bud)) / int(bud)
    except Exception: exc = float('nan')
    m = re.search(r'first_feasible_t=(\S+) src=(\S+) fb_end=(\S+)', err)
    ff, src, fbe = (m.group(1), m.group(2), m.group(3)) if m else ('-1', 'none', '-1')
    return (f"{A.label},{f},{seed},{d.get('valid','?')},{d.get('points','0')},{cost.strip()},{bud.strip()},"
            f"{exc:.5f},{wall:.3f},{ff},{src},{fbe},{rc},{d.get('reason','').replace(',',';')}")

jobs = [(f, s) for f in A.files for s in seeds]
with open(A.out, 'w') as fo:
    fo.write('label,instance,seed,valid,points,cost,budget,excess_pct,wall_s,first_feasible_t,src,fb_end,rc,reason\n')
    with cf.ThreadPoolExecutor(A.jobs) as ex:
        for line in ex.map(one, jobs):
            fo.write(line + '\n'); fo.flush()
