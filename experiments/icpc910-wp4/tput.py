#!/usr/bin/env python3
"""Paired SA throughput from W4I lines.  tput.py A.w4 B.w4 [C.w4 ...] (ratios vs the first file)"""
import sys, math, collections, os
man = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'manifest.tsv')
k2id = {}
head = None
for line in open(man):
    f = line.rstrip('\n').split('\t')
    if head is None: head = f; continue
    r = dict(zip(head, f))
    with open(r['path']) as fi: n, l0, b = fi.readline().split()[:3]
    k2id[(n, b)] = r['id']
def load(fn):
    d = {}
    for line in open(fn):
        if not line.startswith('W4I'): continue
        kv = dict(x.split('=', 1) for x in line.split()[1:])
        d[(kv['N'], kv['B'], kv['seed'])] = (int(kv['iter']) / (float(kv['sa1']) - float(kv['sa0'])) / 1e6, float(kv['key']))
    return d
fs = [load(f) for f in sys.argv[1:]]
keys = sorted(set(fs[0]).intersection(*fs[1:]), key=lambda k: k2id.get(k[:2], ''))
logs = collections.defaultdict(list)
print('inst seed  ' + '  '.join(os.path.basename(f) for f in sys.argv[1:]))
for k in keys:
    base = fs[0][k][0]
    row = [f'{fs[0][k][0]:6.2f}M']
    for j, f in enumerate(fs[1:], 1):
        r = f[k][0] / base; logs[j].append(math.log(r)); row.append(f'{r:5.3f}')
    print(f'{k2id.get(k[:2], "?"):34s} {k[2]:8s} ' + ' '.join(row))
for j in logs:
    print(f'geomean ratio {sys.argv[j+1]}: {math.exp(sum(logs[j]) / len(logs[j])):.4f} over {len(logs[j])} runs')
