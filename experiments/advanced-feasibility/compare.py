#!/usr/bin/env python3
"""Paired baseline-vs-candidate table from bench.py CSVs.
usage: compare.py BASE_LABEL CAND_LABEL CSV...   (rows are matched on instance basename + seed)
Prints per instance-set: runs, valid (base/cand), points (base/cand), paired points difference
with standard error, max wall, median and p90 first-feasible time; then the runs whose validity
differs."""
import csv, collections, math, os, sys
bl, cl = sys.argv[1], sys.argv[2]
rows = []
for p in sys.argv[3:]: rows += list(csv.DictReader(open(p)))
by = collections.defaultdict(dict)
for r in rows:
    if r['label'] in (bl, cl): by[(os.path.basename(os.path.dirname(r['instance'])), os.path.basename(r['instance']), r['seed'])][r['label']] = r
sets = collections.defaultdict(list)
for k, d in by.items():
    if bl in d and cl in d: sets[k[0]].append((k, d[bl], d[cl]))
def ff(r): v = float(r['first_feasible_t']); return v if v >= 0 else 99.0
print(f"| set | runs | valid {bl} | valid {cl} | points {bl} | points {cl} | paired diff +- se | max wall {bl}/{cl} | median FF {bl}/{cl} | p90 FF {bl}/{cl} |")
print("|---|---|---|---|---|---|---|---|---|---|")
tot = [0, 0, 0, 0.0, 0.0, []]
for s in sorted(sets):
    L = sets[s]; n = len(L)
    vb = sum(b['valid'] == 'yes' for _, b, _ in L); vc = sum(c['valid'] == 'yes' for _, _, c in L)
    pb = sum(float(b['points']) for _, b, _ in L); pc = sum(float(c['points']) for _, _, c in L)
    d = [float(c['points']) - float(b['points']) for _, b, c in L]
    m = sum(d) / n; se = (sum((x - m) ** 2 for x in d) / max(1, n - 1)) ** 0.5 / n ** 0.5
    fb = sorted(ff(b) for _, b, _ in L); fc = sorted(ff(c) for _, _, c in L)
    wb = max(float(b['wall_s']) for _, b, _ in L); wc = max(float(c['wall_s']) for _, _, c in L)
    print(f"| {s} | {n} | {vb} | {vc} | {pb:.2f} | {pc:.2f} | {sum(d):+.2f} +- {se * n:.2f} | {wb:.3f}/{wc:.3f} | {fb[n // 2]:.3f}/{fc[n // 2]:.3f} | {fb[int(n * 0.9)]:.3f}/{fc[int(n * 0.9)]:.3f} |")
    tot[0] += n; tot[1] += vb; tot[2] += vc; tot[3] += pb; tot[4] += pc; tot[5] += d
n = tot[0]
if n:
    m = sum(tot[5]) / n; se = (sum((x - m) ** 2 for x in tot[5]) / max(1, n - 1)) ** 0.5 / n ** 0.5
    print(f"| **all** | {n} | {tot[1]} | {tot[2]} | {tot[3]:.2f} | {tot[4]:.2f} | {sum(tot[5]):+.2f} +- {se * n:.2f} | | | |")
print()
print("validity changes:")
for s in sorted(sets):
    for k, b, c in sorted(sets[s]):
        if b['valid'] != c['valid']:
            print(f"  {s}/{k[1]} seed {k[2]}: {bl}={b['valid']} ({float(b['excess_pct']):+.4f}%) {cl}={c['valid']} ({float(c['excess_pct']):+.4f}%)")
