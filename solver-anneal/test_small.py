#!/usr/bin/env python3
"""Small-case tests against the exhaustive oracle.
usage: test_small.py SOLVER SCORER BRUTE WORKDIR [N_EDF_CASES] [N_OPT_CASES] [TL]
 1) EDF structural feasibility vs enumeration on unplanted 'raw' instances (N=1..8).
 2) Full solver (pd and sa) vs exhaustive optimum on planted families (N=2..9)."""
import os, subprocess, sys
solver, scorer, brute, wd = sys.argv[1:5]
nedf = int(sys.argv[5]) if len(sys.argv) > 5 else 400
nopt = int(sys.argv[6]) if len(sys.argv) > 6 else 120
tl = sys.argv[7] if len(sys.argv) > 7 else '0.2'
here = os.path.dirname(os.path.abspath(__file__))
os.makedirs(wd, exist_ok=True)
inst, outp = os.path.join(wd, 'small.in'), os.path.join(wd, 'small.out')

def gen(fam, n, seed):
    with open(inst, 'w') as f:
        subprocess.run([sys.executable, '-I', os.path.join(here, 'gen.py'), fam, str(n), str(seed)], stdout=f, check=True)

def run(env):
    e = dict(os.environ); e.update(env)
    with open(inst) as fi, open(outp, 'w') as fo:
        subprocess.run([solver], stdin=fi, stdout=fo, env=e, check=True)
    return open(outp).read()

def score():
    s = subprocess.run([scorer, inst, outp], capture_output=True, text=True).stdout
    d = dict(l.split(': ', 1) for l in s.strip().splitlines() if ': ' in l)
    return d['valid'] == 'yes', float(d['points'])

def oracle():
    with open(inst) as fi:
        s = subprocess.run([brute], stdin=fi, capture_output=True, text=True).stdout
    return dict(kv.split('=') for kv in s.split())

# 1) EDF
agree = disagree = 0; nfeas = 0
for c in range(nedf):
    n = 1 + c % 8
    gen('raw', n, 1000 + c)
    o = oracle(); exists = o['struct'] == '1'
    out = run({'ANNEAL_EDFONLY': '1'}).strip()
    got = out != 'NONE'
    ok = (got == exists)
    if got: ok = ok and score()[0]
    nfeas += exists
    if ok: agree += 1
    else:
        disagree += 1; print('EDF DISAGREE raw', n, 1000 + c, 'exists', exists, 'out', out)
print(f'EDF: {agree}/{nedf} agree ({nfeas} structurally feasible, {nedf - nfeas} infeasible), disagreements={disagree}')

# 2) optimality
fams = ['cost', 'collab', 'risk', 'mixed']
for mode in ['pd', 'sa']:
    res = {'opt': 0, 'subopt': 0, 'invalid': 0}; gap = 0.0; worst = (0, None)
    for c in range(nopt):
        fam, n, seed = fams[c % 4], 2 + (c // 4) % 8, 5000 + c
        gen(fam, n, seed)
        o = oracle(); best = float(o['best'])
        run({'ANNEAL_MODE': mode, 'ANNEAL_TL': tl})
        v, p = score()
        if not v: res['invalid'] += 1; print('INVALID', mode, fam, n, seed); continue
        if p >= best - 1e-7: res['opt'] += 1
        else:
            res['subopt'] += 1; gap += best - p
            if best - p > worst[0]: worst = (best - p, (fam, n, seed, p, best))
    print(f'OPT mode={mode} TL={tl}: {res} total_gap={gap:.6f} worst={worst}')
