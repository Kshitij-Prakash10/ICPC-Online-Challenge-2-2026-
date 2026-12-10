#!/usr/bin/env python3
"""Paired benchmark: generates (or reuses) instances, runs each configuration sequentially,
scores with the reference scorer, writes CSV.
usage: bench.py SOLVER SCORER OUTCSV INSTDIR FAMILIES NS SEEDS CONFIGS
  FAMILIES: comma list (cost,collab,risk,mixed); NS: comma list; SEEDS: e.g. 1-6 or 101,102
  CONFIGS: ';'-separated configs, each 'name:K=V,K=V' (e.g. 'pd:ANNEAL_MODE=pd;sa:ANNEAL_MODE=sa')"""
import csv, os, subprocess, sys, time, tempfile
solver, scorer, outcsv, idir, fams, ns, seeds, cfgs = sys.argv[1:9]
here = os.path.dirname(os.path.abspath(__file__))
def rng(s):
    r = []
    for part in s.split(','):
        if '-' in part: a, b = map(int, part.split('-')); r += range(a, b + 1)
        else: r.append(int(part))
    return r
configs = []
for c in cfgs.split(';'):
    name, _, kv = c.partition(':')
    configs.append((name, dict(x.split('=', 1) for x in kv.split(',') if x)))
os.makedirs(idir, exist_ok=True)
rows = []
fw = open(outcsv, 'w', newline=''); w = csv.writer(fw)
w.writerow(['family', 'N', 'seed', 'config', 'valid', 'points', 'wall', 'reason', 'stats'])
for fam in fams.split(','):
    for n in rng(ns):
        for sd in rng(seeds):
            inst = os.path.join(idir, f'{fam}_{n}_{sd}.in')
            if not os.path.exists(inst):
                with open(inst, 'w') as f:
                    subprocess.run([sys.executable, '-I', os.path.join(here, 'gen.py'), fam, str(n), str(sd)], stdout=f, check=True)
            for name, env in configs:
                e = dict(os.environ); e.update(env); e['ANNEAL_STATS'] = '1'
                t = time.monotonic()
                with open(inst) as fi:
                    p = subprocess.run([solver], stdin=fi, capture_output=True, env=e)
                wall = time.monotonic() - t
                with tempfile.NamedTemporaryFile('wb', delete=False) as fo:
                    fo.write(p.stdout); op = fo.name
                s = subprocess.run([scorer, inst, op], capture_output=True, text=True).stdout
                os.unlink(op)
                d = dict(l.split(': ', 1) for l in s.strip().splitlines() if ': ' in l)
                st = ' '.join(l for l in p.stderr.decode().splitlines())
                w.writerow([fam, n, sd, name, d.get('valid'), d.get('points'), f'{wall:.3f}', d.get('reason', ''), st]); fw.flush()
                print(fam, n, sd, name, d.get('valid'), d.get('points'), f'{wall:.3f}', flush=True)
