#!/usr/bin/env python3
"""Paired summary of a bench CSV. usage: summarize.py CSV BASECONFIG OTHERCONFIG"""
import csv, sys, statistics as stt, re
rows = list(csv.DictReader(open(sys.argv[1])))
a, b = sys.argv[2], sys.argv[3]
d = {}
for r in rows: d[(r['family'], r['N'], r['seed'], r['config'])] = r
keys = sorted({k[:3] for k in d})
fam = {}
inval = {a: 0, b: 0}; walls = {a: [], b: []}; tb = {a: [], b: []}
for k in keys:
    ra, rb = d.get(k + (a,)), d.get(k + (b,))
    if not ra or not rb: continue
    for c, r in ((a, ra), (b, rb)):
        if r['valid'] != 'yes': inval[c] += 1
        walls[c].append(float(r['wall']))
        m = re.search(r't_best=([\d.]+)', r['stats']); tb[c].append(float(m.group(1)) if m else float('nan'))
    pa, pb = float(ra['points']), float(rb['points'])
    f = fam.setdefault(k[0], [])
    f.append(pb - pa)
tot = []
print(f'paired delta = {b} - {a} (points)')
for f, v in fam.items():
    tot += v
    print(f'{f:7s} n={len(v):3d} mean={stt.mean(v):+.4f} median={stt.median(v):+.4f} wins={sum(x>1e-9 for x in v)} losses={sum(x<-1e-9 for x in v)} ties={sum(abs(x)<=1e-9 for x in v)} min={min(v):+.4f} max={max(v):+.4f}')
print(f'ALL     n={len(tot):3d} mean={stt.mean(tot):+.4f} sum={sum(tot):+.4f} wins={sum(x>1e-9 for x in tot)} losses={sum(x<-1e-9 for x in tot)}')
for c in (a, b):
    print(f'{c}: invalid={inval[c]} wall max={max(walls[c]):.3f} mean={stt.mean(walls[c]):.3f} t_best median={stt.median(tb[c]):.3f}')
