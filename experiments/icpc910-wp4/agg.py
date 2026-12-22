#!/usr/bin/env python3
"""Aggregate W4 diagnostic lines.  agg.py FILE.w4 [--manifest M] [--per-inst] [--by-family]"""
import argparse, collections, re, os

ap = argparse.ArgumentParser()
ap.add_argument('w4'); ap.add_argument('--manifest', default=os.path.join(os.path.dirname(__file__), '..', '..', 'manifest.tsv'))
ap.add_argument('--per-inst', action='store_true'); ap.add_argument('--group', default='')
a = ap.parse_args()

key2inst = {}
head = None
for line in open(a.manifest):
    f = line.rstrip('\n').split('\t')
    if head is None: head = f; continue
    r = dict(zip(head, f))
    with open(r['path']) as fi:
        n, l0, b = fi.readline().split()[:3]
    key2inst[(n, b)] = r

kv = lambda s: dict(x.split('=', 1) for x in s.split()[1:] if '=' in x)
H = {}; rows = []
for line in open(a.w4):
    if line.startswith('W4H '):
        d = kv(line); H[(d['N'], d['B'], d['seed'])] = d
    elif line.startswith('W4 '):
        rows.append(kv(line))
OPS = ['adj', 'ins', 'blk', 'arc', 'swp', 'rev']
NUM = ['att', 'leg', 'feas', 'acc', 'imp', 'accPen', 'posTrue', 'negTrue', 'posPen', 'incN', 'incGain', 'dist', 'cyc', 'cycN']


def table(sel, title):
    agg = collections.defaultdict(lambda: collections.defaultdict(float))
    ns = collections.defaultdict(float)
    for d in sel:
        h = H[(d['N'], d['B'], d['seed'])]; ghz = float(h['ghz'])
        k = (int(d['ph']), d['op'])
        for x in NUM: agg[k][x] += float(d[x])
        # time estimate: attempts * mean sampled ns of this (inst, ph, op)
        c, cn = float(d['cyc']), float(d['cycN'])
        if cn > 0: ns[k] += float(d['att']) * c / cn / ghz
    print(f'== {title}')
    print('ph op   share  legal  bfail  accept  imp/att  ns/att  posT/att   posT/us  inc/us    incN  incGain  dist')
    for ph in range(6):
        tot = sum(agg[(ph, o)]['att'] for o in OPS)
        if not tot: continue
        for o in OPS:
            g = agg[(ph, o)]
            if not g['att']: continue
            t_us = ns[(ph, o)] / 1000
            print(f"{ph}  {o:4s} {g['att']/tot:6.3f} {g['leg']/g['att']:6.3f} {(g['leg']-g['feas'])/max(1,g['leg']):6.3f} {g['acc']/max(1,g['feas']):7.4f} {g['imp']/g['att']:8.5f} {ns[(ph,o)]/g['att']:7.1f} {g['posTrue']/g['att']:9.2e} {g['posTrue']/max(1e-9,t_us):9.2e} {g['incGain']/max(1e-9,t_us):9.2e} {g['incN']:7.0f} {g['incGain']:8.4f} {g['dist']/max(1,g['acc']):5.1f}")


if a.per_inst:
    keys = sorted(set((d['N'], d['B'], d['seed']) for d in rows), key=lambda k: key2inst.get(k[:2], {}).get('id', ''))
    for k in keys:
        inst = key2inst.get(k[:2], {}); h = H[k]
        table([d for d in rows if (d['N'], d['B'], d['seed']) == k],
              f"{inst.get('id','?')} fam={inst.get('family','?')} seed={k[2]} sa0={h['sa0']} prom={h['prom']} promms={float(h['promcyc'])/float(h['ghz'])/1e6:.1f} keySA={h['keySA']} keyFin={h['keyFin']} tBestSA={h['tBestSA']} iter={h['iter']}")
elif a.group:
    groups = collections.defaultdict(list)
    for d in rows:
        inst = key2inst.get((d['N'], d['B']), {})
        groups[inst.get(a.group, '?')].append(d)
    for g in sorted(groups): table(groups[g], f'{a.group}={g}')
else:
    table(rows, 'ALL')
# header summary
print('== headers: inst sa0 prom promms iter Mit/s keyFin-keySA tBestSA/end')
for k, h in sorted(H.items(), key=lambda kv: key2inst.get(kv[0][:2], {}).get('id', '')):
    inst = key2inst.get(k[:2], {})
    dur = float(h['sa1']) - float(h['sa0'])
    print(f"{inst.get('id','?'):36s} {k[2]:8s} sa0={float(h['sa0']):.3f} prom={int(float(h['prom'])):6d} promms={float(h['promcyc'])/float(h['ghz'])/1e6:7.1f} Mit/s={int(h['iter'])/max(1e-9,dur)/1e6:5.2f} dFin={float(h['keyFin'])-float(h['keySA']):.2e} tBest={float(h['tBestSA']):.3f} drift={h['drift']}")
