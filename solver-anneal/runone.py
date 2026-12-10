#!/usr/bin/env python3
"""Run solver on one instance, score with the reference scorer, print one CSV-ish line.
usage: runone.py SOLVER SCORER INSTANCE [ENV=VAL ...]"""
import os, resource, subprocess, sys, time, tempfile
solver, scorer, inst = sys.argv[1:4]
env = dict(os.environ)
for kv in sys.argv[4:]:
    k, v = kv.split('=', 1); env[k] = v
env['ANNEAL_STATS'] = '1'
t = time.monotonic()
with open(inst, 'rb') as fi:
    p = subprocess.run([solver], stdin=fi, capture_output=True, env=env)
wall = time.monotonic() - t
rss = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
with tempfile.NamedTemporaryFile('wb', delete=False) as fo:
    fo.write(p.stdout); outp = fo.name
s = subprocess.run([scorer, inst, outp], capture_output=True, text=True)
os.unlink(outp)
d = dict(l.split(': ', 1) for l in s.stdout.strip().splitlines() if ': ' in l)
stats = [l for l in p.stderr.decode().splitlines() if l.startswith('STATS')]
other = [l for l in p.stderr.decode().splitlines() if not l.startswith('STATS')]
print(f"{os.path.basename(inst)} rc={p.returncode} valid={d.get('valid')} points={d.get('points')} "
      f"wall={wall:.3f} maxrss_kb={rss} reason={d.get('reason','-').replace(' ','_')} | "
      + (stats[0] if stats else '') + (' | ' + ' ; '.join(other) if other else ''))
