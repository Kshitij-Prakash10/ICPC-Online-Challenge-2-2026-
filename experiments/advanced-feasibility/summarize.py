#!/usr/bin/env python3
"""Summarise bench.py CSVs: per label and instance group, valid count, points, timing.
usage: summarize.py CSV... [--by-instance]"""
import csv, collections, os, sys, statistics as st
by_inst = '--by-instance' in sys.argv
rows = []
for p in [a for a in sys.argv[1:] if not a.startswith('--')]:
    rows += list(csv.DictReader(open(p)))
def group(inst):
    d = os.path.basename(os.path.dirname(inst)); return d
agg = collections.defaultdict(list)
for r in rows: agg[(r['label'], group(r['instance']))].append(r)
print(f"{'label':28s} {'set':6s} {'runs':>4s} {'valid':>5s} {'points':>10s} {'maxwall':>7s} {'medFF':>6s} {'p90FF':>6s} {'worstExc%':>9s}")
for (lab, g), rs in sorted(agg.items(), key=lambda x: (x[0][1], x[0][0])):
    v = sum(r['valid'] == 'yes' for r in rs); pts = sum(float(r['points']) for r in rs)
    ff = sorted(float(r['first_feasible_t']) if float(r['first_feasible_t']) >= 0 else 99 for r in rs)
    exc = max(float(r['excess_pct']) for r in rs)
    print(f"{lab:28s} {g:6s} {len(rs):4d} {v:5d} {pts:10.3f} {max(float(r['wall_s']) for r in rs):7.3f} {ff[len(ff)//2]:6.3f} {ff[int(len(ff)*0.9)]:6.3f} {exc:9.4f}")
if by_inst:
    inst = collections.defaultdict(dict)
    for r in rows: inst[(os.path.basename(r['instance']), r['seed'])][r['label']] = r
    labels = sorted({r['label'] for r in rows})
    print('instance,seed,' + ','.join(f"{l}_valid,{l}_exc,{l}_ff" for l in labels))
    for k in sorted(inst):
        print(','.join(k) + ',' + ','.join(f"{inst[k][l]['valid']},{float(inst[k][l]['excess_pct']):.4f},{inst[k][l]['first_feasible_t']}" if l in inst[k] else ',,' for l in labels))
