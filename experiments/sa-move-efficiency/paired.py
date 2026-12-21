#!/usr/bin/env python3
"""paired.py results.csv BASE_TAG NEW_TAG: paired deltas (new - base) per (instance, seed),
overall and per family (instance name up to the size field), 95% CI (normal approx.),
wins/losses, worst loss, validity counts and max wall time."""
import sys, csv, math, re
from collections import defaultdict
rows = list(csv.reader(open(sys.argv[1])))
A, Bt = sys.argv[2], sys.argv[3]
d = defaultdict(dict)
for tag, inst, seed, valid, pts, wall in rows:
    d[(inst, seed)][tag] = (int(valid), float(pts), int(wall))
def fam(inst):
    # headroom set: stmt__/corp__ prefixes; release suite: <family>-n<N>-s<seed>;
    # tight corpora: *_it / *_ut suffix
    m = re.match(r'(?:(stmt|corp|rel)__)?(.*?)[-_]n\d+', inst)
    if not m: return inst
    if m.group(1): return ('hr-' + m.group(1)) + ':' + m.group(2)
    if inst.endswith('_it') or inst.endswith('_ut'): return inst[-2:] + ':' + m.group(2)
    return 'rel:' + m.group(2)
def ci(x):
    n = len(x); m = sum(x) / n
    if n < 2: return m, float('nan')
    sd = math.sqrt(sum((v - m) ** 2 for v in x) / (n - 1))
    return m, 1.96 * sd / math.sqrt(n)
groups = defaultdict(list); suites = defaultdict(list); allx = []; val = {A: 0, Bt: 0}; wall = {A: 0, Bt: 0}; worst = (0, None)
for k, v in sorted(d.items()):
    if A not in v or Bt not in v: continue
    for t in (A, Bt): val[t] += v[t][0]; wall[t] = max(wall[t], v[t][2])
    x = v[Bt][1] - v[A][1]
    allx.append(x); groups[fam(k[0])].append(x); suites[fam(k[0]).split(':')[0]].append(x)
    if x < worst[0]: worst = (x, k)
def line(name, x):
    m, h = ci(x); w = sum(v > 1e-9 for v in x); l = sum(v < -1e-9 for v in x)
    sig = '' if math.isnan(h) else ('+' if m - h > 0 else ('-' if m + h < 0 else ''))
    print(f"| {name} | {len(x)} | {m:+.3f} | ±{h:.3f} | {w}/{l} | {min(x):+.3f} | {sig} |")
print(f"| family | n | mean delta | 95% CI | wins/losses | worst | sig |\n|---|---|---|---|---|---|---|")
for g in sorted(groups): line(g, groups[g])
for g in sorted(suites): line('suite ' + g, suites[g])
line('ALL', allx)
print(f"\nvalid: {A} {val[A]}/{len(allx)}, {Bt} {val[Bt]}/{len(allx)}; max wall ms: {A} {wall[A]}, {Bt} {wall[Bt]}; worst loss {worst[0]:+.3f} at {worst[1]}")
