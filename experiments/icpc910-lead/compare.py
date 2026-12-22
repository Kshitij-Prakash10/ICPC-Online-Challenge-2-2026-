#!/usr/bin/env python3
"""Paired comparison of two variants in run.py output.

  compare.py rows.jsonl [more.jsonl] --a BASE --b NEW [--seeds default,1,2] [--boot 2000]
Invalid/crash/timeout count as 0 points. Repeats (seeds) are averaged within each input first;
CIs come from a bootstrap over inputs, resampled within family strata.
"""
import argparse, json, random, statistics as st
from collections import defaultdict

ap = argparse.ArgumentParser()
ap.add_argument('files', nargs='+'); ap.add_argument('--a', required=True); ap.add_argument('--b', required=True)
ap.add_argument('--seeds'); ap.add_argument('--boot', type=int, default=2000); ap.add_argument('--top', type=int, default=8)
ap.add_argument('--panel', help='manifest with a panel column: keep only its panel=1 inputs'); ap.add_argument('--csv', help='write the raw paired rows here')
a = ap.parse_args()
rows = [json.loads(l) for f in a.files for l in open(f) if l.strip()]
if a.seeds:
    keep = set(a.seeds.split(','));
    rows = [r for r in rows if str(r['seed']) in keep]
if a.panel:
    with open(a.panel) as f:
        head = f.readline().rstrip('\n').split('\t'); keep = {r['id'] for r in (dict(zip(head, l.rstrip('\n').split('\t'))) for l in f) if r.get('panel') == '1'}
    rows = [r for r in rows if r['id'] in keep]
by = defaultdict(dict)
for r in rows:
    if r['variant'] in (a.a, a.b): by[(r['id'], str(r['seed']))][r['variant']] = r
pairs = [(k, v[a.a], v[a.b]) for k, v in by.items() if a.a in v and a.b in v]
pts = lambda r: r['points'] if r['valid'] else 0.0
if a.csv:
    import csv
    cols = ['valid', 'points', 'cost', 'budget', 'gain', 'risk', 'wall_s', 'cpu_s', 'maxrss_kib', 'rc']
    with open(a.csv, 'w', newline='') as f:
        w = csv.writer(f); w.writerow(['id', 'family', 'n', 'seed'] + [f'{v}_{c}' for v in (a.a, a.b) for c in cols] + ['delta'])
        for (iid, seed), x, y in sorted(pairs, key=lambda p: (p[1]['family'], p[0])):
            w.writerow([iid, x['family'], x['n'], seed] + [r.get(c, '') for r in (x, y) for c in cols] + [round(pts(y) - pts(x), 6)])
per_in = defaultdict(list); fam = {}
for (iid, seed), x, y in pairs:
    per_in[iid].append((pts(x), pts(y))); fam[iid] = x['family']
d_in = {i: st.mean(y - x for x, y in v) for i, v in per_in.items()}
A_in = {i: st.mean(x for x, _ in v) for i, v in per_in.items()}; B_in = {i: st.mean(y for _, y in v) for i, v in per_in.items()}
strata = defaultdict(list)
for i in d_in: strata[fam[i]].append(i)
# families with fewer than 4 inputs add no resampling variance on their own: pool them by
# coarse group (prefix before '_') and then into one 'other' stratum, so the CI is not too narrow
pooled = defaultdict(list)
for f, ids in strata.items():
    pooled[f if len(ids) >= 4 else 'grp:' + f.split('_')[0]] += ids
strata = defaultdict(list)
for f, ids in pooled.items(): strata[f if len(ids) >= 4 else 'other'] += ids
rng = random.Random(12345); boots = []
for _ in range(a.boot):
    s = []
    for f, ids in strata.items(): s += [d_in[rng.choice(ids)] for _ in ids]
    boots.append(st.mean(s))
boots.sort(); lo, hi = boots[int(0.025 * len(boots))], boots[int(0.975 * len(boots)) - 1]
m = st.mean(d_in.values())
w = sum(d > 1e-9 for d in d_in.values()); l = sum(d < -1e-9 for d in d_in.values())
inval = {v: sum(1 for _, x, y in pairs for r in (x, y) if r['variant'] == v and not r['valid']) for v in (a.a, a.b)}
walls = {v: sorted(r['wall_s'] for _, x, y in pairs for r in (x, y) if r['variant'] == v) for v in (a.a, a.b)}
rss = {v: max((r.get('maxrss_kib') or 0) for _, x, y in pairs for r in (x, y) if r['variant'] == v) for v in (a.a, a.b)}
print(f'inputs={len(d_in)} runs/variant={len(pairs)}  {a.a}: {st.mean(A_in.values()):.4f}  {a.b}: {st.mean(B_in.values()):.4f}  (mean points per input)')
print(f'raw totals over all runs: {a.a} {sum(pts(x) for _, x, _ in pairs):.4f}  {a.b} {sum(pts(y) for _, _, y in pairs):.4f}')
print(f'mean paired delta {m:+.4f} per input  [95% stratified bootstrap {lo:+.4f}, {hi:+.4f}]  x25 = {25*m:+.2f}')
print(f'wins/ties/losses by input {w}/{len(d_in)-w-l}/{l}   invalid runs {inval}')
for v in (a.a, a.b):
    ws = walls[v]; print(f'  {v}: wall p95 {ws[int(0.95*(len(ws)-1))]:.3f}s max {ws[-1]:.3f}s  peak RSS {rss[v]/1024:.1f} MB')
print('per family (mean delta, inputs):')
fams = defaultdict(list)
for i in d_in: fams[fam[i]].append(i)
for f in sorted(fams): print(f'  {f:24s} {st.mean(d_in[i] for i in fams[f]):+8.4f}  n={len(fams[f])}')
print('bootstrap strata:', {f: len(v) for f, v in sorted(strata.items())})
print('worst inputs:'); [print(f'  {i:40s} {d_in[i]:+.4f}') for i in sorted(d_in, key=d_in.get)[:a.top]]
print('best inputs:'); [print(f'  {i:40s} {d_in[i]:+.4f}') for i in sorted(d_in, key=d_in.get, reverse=True)[:min(4,a.top)]]
