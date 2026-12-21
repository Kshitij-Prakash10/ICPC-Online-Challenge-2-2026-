#!/usr/bin/env python3
# analyze.py rv.csv dev.txt -> markdown tables (paired final vs base)
import sys, os, re, math, collections
rv, devf = sys.argv[1], sys.argv[2]
dev = set(l.strip() for l in open(devf))
R = collections.defaultdict(dict); W = collections.defaultdict(float); V = collections.Counter(); TR = {}
for l in open(rv):
    p = l.rstrip('\n').split(',', 7)
    t, inst, seed, pts, v, w = p[0], os.path.normpath(p[1]), p[2], float(p[3]), int(p[4]), float(p[5])
    R[t][(inst, seed)] = pts; W[(t, inst)] = max(W[(t, inst)], w); V[(t, v)] += 1
    if t == 'final':
        m = re.search(r'ANNEAL drift D=(-?[\d.]+) on=(-?\d)', p[7] if len(p) > 7 else '')
        TR[(inst, seed)] = int(m.group(2)) if m else -1
def suite(inst):
    if '/tester_headroom/' in inst: return 'A-dev(tuned)' if inst in dev else 'A-headroom(rest)'
    if '/sacl/hold/' in inst: return 'A-holdout-gen'
    if '/fresh/' in inst or '/sweep/' in inst: return 'A-holdout-corpus'
    if '/sacl/rel/' in inst: return 'B-release'
    if '/corpus/it/' in inst: return 'C-it'
    if '/corpus/ut/' in inst: return 'C-ut'
    return '?'
def fam(inst):
    b = os.path.basename(inst).replace('.in', ''); b = re.sub(r'^(stmt__|rel__|corp__)', '', b)
    m = re.match(r'([a-z_]+?)[-_]n(\d+)', b)
    f = m.group(1) if m else b
    if '/sacl/rel/' in inst: f += '-n' + m.group(2)
    if '/sacl/hold/' in inst:
        mm = float(re.search(r'-m([\d.]+)$', b).group(1))
        f += '(B<=1.05Cmin)' if mm <= 1.05 else '(B>=1.2Cmin)'
    if inst.startswith('/tmp/claude-0/s/497404932109/scratchpad/tester_headroom') and 'stmt__' in inst: f = 'stmt-' + f
    return f
def stats(d):
    n = len(d); m = sum(d) / n
    sd = math.sqrt(sum((x - m) ** 2 for x in d) / (n - 1)) if n > 1 else 0
    return n, m, 1.96 * sd / math.sqrt(n) if n > 1 else 0
keys = [k for k in R['final'] if k in R['base']]
def row(name, ks):
    d = [R['final'][k] - R['base'][k] for k in ks]
    n, m, c = stats(d)
    wn = sum(x > 1e-9 for x in d); ls = sum(x < -1e-9 for x in d)
    trg = sum(TR.get(k) == 1 for k in ks)
    vb = sum(R['base'][k] > 0 for k in ks); vf = sum(R['final'][k] > 0 for k in ks)
    wb = max(W[('base', k[0])] for k in ks); wf = max(W[('final', k[0])] for k in ks)
    sig = '' if n < 3 else (' (*)' if m - c > 0 else (' (-)' if m + c < 0 else ''))
    return f"| {name} | {n} | {m:+.4f} ± {c:.4f}{sig} | {wn}/{ls} | {min(d):+.3f} | {max(d):+.3f} | {trg} | {vb}/{vf} | {wb:.2f}/{wf:.2f} |"
H = "| group | runs | mean delta ± 95% CI | W/L | worst | best | triggered | positive-score base/final | max wall base/final (s) |\n|---|---|---|---|---|---|---|---|---|"
S = collections.defaultdict(list)
for k in keys: S[suite(k[0])].append(k)
print("### Per suite\n"); print(H)
for s in sorted(S): print(row(s, S[s]))
print(row('ALL', keys))
print(row('ALL excluding A-dev(tuned)', [k for k in keys if suite(k[0]) != 'A-dev(tuned)']))
print(row('triggered runs only', [k for k in keys if TR.get(k) == 1]))
print(row('not-triggered runs', [k for k in keys if TR.get(k) != 1]))
for s in sorted(S):
    print(f"\n### {s} per family\n"); print(H)
    F = collections.defaultdict(list)
    for k in S[s]: F[fam(k[0])].append(k)
    for f in sorted(F): print(row(f, F[f]))
print(f"\nvalidity counters: {dict(V)}")
