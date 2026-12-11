#!/usr/bin/env python3
"""Small-N (2..9) differential test of a solver against the exhaustive oracle.

For each generated instance: oracle (solver-budget/oracle.cpp) gives the optimum; the instance is
also re-budgeted to B = exact minimum cost ("tight" variant).  The solver is run on the default
path and on the heuristic path (SB_NOEXACT=1, MERGED_TL=<tl>); each output is judged by the
unmodified reference scorer.  Reports invalid outputs and points gaps vs the optimum.

usage: oracle_check.py --bin B --scorer S --oracle O --work DIR [--per-fam K] [--tl 0.8]
"""
import argparse, os, re, subprocess, sys, random, json
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'evaluator'))
from instances import generate as evgen  # noqa

ap = argparse.ArgumentParser()
for a in ('--bin', '--scorer', '--oracle', '--work'): ap.add_argument(a, required=True)
ap.add_argument('--per-fam', type=int, default=8); ap.add_argument('--tl', default='0.8')
ap.add_argument('--seed0', type=int, default=1)
A = ap.parse_args()
os.makedirs(A.work, exist_ok=True)

def sh(cmd, out):
    with open(out, 'w') as f: subprocess.run(cmd, stdout=f, check=True)

def make(fam_src, fam, n, seed, path):
    if fam_src == 'stress': sh([sys.executable, os.path.join(ROOT, 'reviews/tests/gen_stress.py'), fam, str(n), str(seed)], path)
    elif fam_src == 'anneal': sh([sys.executable, os.path.join(ROOT, 'solver-anneal/gen.py'), fam, str(n), str(seed)], path)
    elif fam_src == 'budget': sh([sys.executable, os.path.join(ROOT, 'solver-budget/gen.py'), str(n), fam, str(seed)], path)
    elif fam_src == 'eval':
        open(path, 'w').write(evgen(fam, n, 100000 + seed).encode())

def oracle(p):
    r = subprocess.run([A.oracle, p], capture_output=True, text=True, check=True).stdout.split()
    return int(r[0]), int(r[1]), float(r[2])

def score(inst, outp):
    r = subprocess.run([A.scorer, inst, outp], capture_output=True, text=True).stdout
    m = re.search(r'points: ([0-9.]+)', r)
    return ('valid: yes' in r), float(m.group(1)) if m else 0.0, r.strip().replace('\n', '; ')

def runsol(inst, env, outp):
    e = dict(os.environ, **env)
    with open(inst, 'rb') as fi, open(outp, 'wb') as fo:
        p = subprocess.run([A.bin], stdin=fi, stdout=fo, stderr=subprocess.PIPE, env=e)
    return p.returncode

def rebudget(src, dst, B):
    t = open(src).read().split('\n', 1)
    n, L0, _ = t[0].split()
    open(dst, 'w').write(f"{n} {L0} {B}\n" + t[1])

FAMS = [('stress', f) for f in ('rand', 'deepunlock', 'entangled', 'riskgain', 'zeroout', 'skew', 'ties', 'sidney')] + \
       [('anneal', f) for f in ('cost', 'collab', 'risk', 'mixed', 'trap', 'trap2')] + \
       [('budget', f) for f in ('cost', 'collab', 'risk', 'mixed', 'unlock')] + \
       [('eval', f) for f in ('cost', 'gain', 'risk', 'mixed')]
rnd = random.Random(7)
stats = dict(instances=0, runs=0, invalid=0, crash=0, suboptimal=0, skipped_infeasible=0)
gaps = {'default': [], 'heur': []}
fails = []
for src, fam in FAMS:
    for k in range(A.per_fam):
        n = 2 + (k % 8); seed = A.seed0 + k
        base = os.path.join(A.work, f'{src}_{fam}_n{n}_s{seed}.in')
        try: make(src, fam, n, seed, base)
        except Exception as ex: print('genfail', base, ex); continue
        feas, mincost, best = oracle(base)
        variants = [(base, best)]
        if feas and mincost >= 1:
            tight = base[:-3] + '_tight.in'; rebudget(base, tight, mincost)
            f2, _, b2 = oracle(tight); variants.append((tight, b2))
        for inst, opt in variants:
            f, mc, opt = oracle(inst)
            # oracle prints 0 if no budget-feasible order exists; a points-0 optimum may still be feasible
            if not f or mc < 0 or mc > int(open(inst).read().split()[2]):
                stats['skipped_infeasible'] += 1; continue
            stats['instances'] += 1
            for mode, env in (('default', {}), ('heur', {'SB_NOEXACT': '1', 'MERGED_TL': A.tl})):
                outp = inst + f'.{mode}.out'
                rc = runsol(inst, env, outp); stats['runs'] += 1
                ok, pts, why = score(inst, outp)
                if rc != 0: stats['crash'] += 1; fails.append((inst, mode, 'rc=%d' % rc))
                if not ok: stats['invalid'] += 1; fails.append((inst, mode, why)); continue
                gap = opt - pts
                gaps[mode].append(gap)
                if gap > 1e-6 * max(1, opt): stats['suboptimal'] += 1; fails.append((inst, mode, f'gap {gap:.6g} opt {opt:.10f} got {pts:.10f}'))
print(json.dumps(stats))
for m, g in gaps.items():
    if g: print(m, 'runs', len(g), 'max_gap', max(g), 'sum_gap', sum(g), 'n_gap>1e-6', sum(x > 1e-6 for x in g))
for f in fails: print('FAIL', *f)
