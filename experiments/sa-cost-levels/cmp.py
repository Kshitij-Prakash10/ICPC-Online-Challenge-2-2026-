#!/usr/bin/env python3
# cmp.py CSV... --base TAG [--fam regex-file-mode]; prints paired deltas per tag vs base
import sys, collections, math, os, re
args = sys.argv[1:]; base = 'base'
if '--base' in args: i = args.index('--base'); base = args[i+1]; del args[i:i+2]
R = collections.defaultdict(dict); W = collections.defaultdict(float); V = collections.defaultdict(lambda: [0,0])
for f in args:
    for l in open(f):
        t, inst, seed, pts, v, w = l.strip().split(',')[:6]
        R[t][(inst, seed)] = float(pts); W[t] = max(W[t], float(w)); V[t][0] += int(v); V[t][1] += 1
def fam(inst):
    b = os.path.basename(inst).replace('.in', '')
    b = re.sub(r'^(stmt__|rel__|corp__)', '', b)
    d = os.path.basename(os.path.dirname(inst))
    m = re.match(r'([a-z_]+?)[-_]n\d+', b)
    return (d + ':' + (m.group(1) if m else b))
def ci(x):
    n = len(x); m = sum(x)/n
    if n < 2: return m, 0
    sd = math.sqrt(sum((a-m)**2 for a in x)/(n-1)); return m, 1.96*sd/math.sqrt(n)
for t in R:
    if t == base: continue
    ks = [k for k in R[t] if k in R[base]]
    if not ks: continue
    d = [R[t][k]-R[base][k] for k in ks]
    m, c = ci(d)
    print(f"== {t}: n={len(d)} mean={m:+.4f} ±{c:.4f}  W/L={sum(x>1e-9 for x in d)}/{sum(x<-1e-9 for x in d)} worst={min(d):+.3f} best={max(d):+.3f} valid={V[t][0]}/{V[t][1]} (base {V[base][0]}/{V[base][1]}) maxwall={W[t]:.2f} (base {W[base]:.2f})")
    F = collections.defaultdict(list)
    for k in ks: F[fam(k[0])].append(R[t][k]-R[base][k])
    for f in sorted(F):
        m, c = ci(F[f]); print(f"   {f:40s} n={len(F[f]):3d} {m:+.4f} ±{c:.4f} worst={min(F[f]):+.3f}")
    if '-v' in args or os.environ.get('V'):
        for k in sorted(ks): print(f"      {os.path.basename(k[0]):45s} s{k[1]} {R[base][k]:8.3f} {R[t][k]-R[base][k]:+.3f}")
