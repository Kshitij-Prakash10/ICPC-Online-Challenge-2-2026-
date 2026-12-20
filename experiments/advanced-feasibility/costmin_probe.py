#!/usr/bin/env python3
"""Cost-minimisation probe: run the front end with FB_COSTMIN=1 (never stops at feasibility, exits
after the fb cutoff) and record the cheapest cost reached and the first time it was <= B.
usage: costmin_probe.py --bin SOLVER --label L [--seeds 1,2,3] [--jobs 3] [--env K=V ...] --out CSV FILES...
CSV: label,instance,seed,excess_pct,t_reach_B   (t_reach_B = -1 if B was never reached)"""
import argparse, concurrent.futures as cf, os, re, subprocess
ap = argparse.ArgumentParser()
ap.add_argument('--bin', required=True); ap.add_argument('--label', required=True)
ap.add_argument('--seeds', default='1'); ap.add_argument('--jobs', type=int, default=3)
ap.add_argument('--env', action='append', default=[]); ap.add_argument('--out', required=True)
ap.add_argument('files', nargs='+')
A = ap.parse_args()
env0 = dict(os.environ, FB_COSTMIN='1')
for kv in A.env: k, v = kv.split('=', 1); env0[k] = v
def one(job):
    f, sd = job
    with open(f, 'rb') as fi:
        p = subprocess.run([A.bin], stdin=fi, capture_output=True, env=dict(env0, MERGED_SEED=str(sd)), timeout=30)
    m = re.search(r'COSTMIN excess=(\S+) t_reach_B=(\S+)', p.stderr.decode())
    ex, tr = (m.group(1), m.group(2)) if m else ('nan', '-1')
    return f"{A.label},{f},{sd},{ex},{tr}"
jobs = [(f, int(s)) for f in A.files for s in A.seeds.split(',')]
with open(A.out, 'w') as fo:
    fo.write('label,instance,seed,excess_pct,t_reach_B\n')
    with cf.ThreadPoolExecutor(A.jobs) as ex:
        for line in ex.map(one, jobs): fo.write(line + '\n'); fo.flush()
