#!/usr/bin/env python3
"""Seed-variability summary. Configs named <mode><seed> (e.g. pd1, sa2). usage: seedsummary.py CSV"""
import csv, sys, statistics as st, collections
rows = list(csv.DictReader(open(sys.argv[1])))
by = collections.defaultdict(lambda: collections.defaultdict(list))
for r in rows:
    by[(r['family'], r['N'], r['seed'])][r['config'].rstrip('0123456789')].append(float(r['points']) if r['valid'] == 'yes' else 0.0)
print('instance            pd(mean±sd, min..max)            sa(mean±sd, min..max)          sa-pd  sa_min>pd_max')
sep = 0
for k, v in sorted(by.items()):
    p, s = v['pd'], v['sa']
    sep += min(s) > max(p)
    print(f'{"_".join(k):18s} {st.mean(p):8.4f}±{st.pstdev(p):.4f} ({min(p):.4f}..{max(p):.4f})  {st.mean(s):8.4f}±{st.pstdev(s):.4f} ({min(s):.4f}..{max(s):.4f})  {st.mean(s)-st.mean(p):+.4f}  {min(s) > max(p)}')
print(f'instances where every SA seed beats every PD seed: {sep}/{len(by)}')
