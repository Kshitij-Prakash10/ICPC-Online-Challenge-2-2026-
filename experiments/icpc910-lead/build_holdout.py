#!/usr/bin/env python3
"""Private holdout (lead only). Fresh seeds disjoint from every screen/dev/release seed."""
import hashlib, os, subprocess, sys, re
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = '/home/user/ICPC-Online-Challenge-2-2026-'
S = '/tmp/claude-0/s/497404932109/scratchpad'
BIN = S + '/icpc910/bin/base_3e2f4bb'
D = os.path.join(HERE, 'inst'); os.makedirs(D, exist_ok=True)
sys.path.insert(0, REPO + '/evaluator'); sys.path.insert(0, REPO + '/experiments/verification')
from instances import generate
from gen_adversarial import FAMILIES, generate_instance
rows = []
def save(iid, fam, text, params):
    p = os.path.join(D, iid + '.in'); open(p, 'w').write(text)
    data = text.encode(); rows.append(dict(id=iid, split='holdout', family=fam, n=int(text.split()[0]),
        sha256=hashlib.sha256(data).hexdigest(), path=p, source=params))
# 1) release-style families, fresh seeds (36)
for fam in ('gain', 'risk', 'mixed', 'cost'):
    for n in (200, 300, 500):
        for k in range(3):
            seed = 910000 + 1000 * ('gain risk mixed cost'.split().index(fam)) + 10 * n + k
            save(f'h_rel_{fam}_n{n}_s{seed}', 'rel_' + fam, generate(fam, n, seed).encode(), f'instances.generate({fam},{n},{seed})')
# 2) adversarial families at N=300, slack 0 (20)
for fam in FAMILIES:
    text, _ = generate_instance(fam, 300, 7301, slack=0.0)
    save(f'h_adv_{fam}_n300_s7301', 'adv_' + fam, text, f'gen_adversarial({fam},300,7301,slack=0)')
# 3) stress families, planted witness at and just above (20)
specs = [(f, n, sl) for f in ('rand', 'deepunlock', 'entangled', 'riskgain', 'zeroout', 'skew', 'sparsegain', 'sidney') for n, sl in ((200, 0.0), (500, 0.01))]
specs += [('rand', 500, 0.002), ('entangled', 500, 0.002), ('zeroout', 500, 0.002), ('ties', 300, 0.05)]
for k, (f, n, sl) in enumerate(specs):
    seed = 7400 + k
    if f in ('riskgain', 'sparsegain'): sl = max(sl, 0.3)
    text = subprocess.run(['python3', REPO + '/reviews/tests/gen_stress.py', f, str(n), str(seed), '--slack', str(sl)], capture_output=True, text=True, check=True).stdout
    save(f'h_stress_{f}_n{n}_s{seed}_sl{sl}', 'stress_' + f, text, f'gen_stress({f},{n},{seed},slack={sl})')
# 4) solver-anneal gen families (10)
for f in ('collab', 'risk', 'mixed', 'cost', 'trap2'):
    for n in (150, 500):
        seed = 8800 + n
        text = subprocess.run(['python3', REPO + '/solver-anneal/gen.py', f, str(n), str(seed)], capture_output=True, text=True, check=True).stdout
        save(f'h_sa_{f}_n{n}_s{seed}', 'sagen_' + f, text, f'solver-anneal/gen.py({f},{n},{seed})')
# 5) statement-like families (headroom generator), B = mult x best-known min cost (16)
G = S + '/tester_headroom/gen/gen.py'
stm = [('cost', n, m) for n in (200, 300, 500) for m in (1.002, 1.01, 1.05)] + [('collab', n, m) for n in (300, 500) for m in (3, 50)] + [('risk', n, m) for n in (300, 500) for m in (1.3, 3)]
for k, (f, n, m) in enumerate(stm):
    seed = 41 + k
    text = subprocess.run(['python3', G, f, str(n), str(seed)], capture_output=True, text=True, check=True).stdout
    err = subprocess.run(['taskset', '-c', '0', BIN], input=text, capture_output=True, text=True, env=dict(os.environ, FB_COSTMIN='1', MERGED_TL='8')).stderr
    ex = float(re.search(r'COSTMIN.*?excess=([-0-9.]+)', err).group(1))
    cmin = round(ex / 100) + 1; B = int(cmin * m) + 1
    lines = text.split('\n', 1); h = lines[0].split(); h[2] = str(B)
    save(f'h_stmt_{f}_n{n}_s{seed}_x{m}', 'stmt_' + f, ' '.join(h) + '\n' + lines[1], f'headroom gen.py({f},{n},{seed}) B={B} cmin~{cmin} mult={m}')
# predefined 25-case mixed panel: every ~4th input across strata, fixed by id order
ids = [r['id'] for r in rows]
panel = set(ids[i] for i in range(0, len(ids), max(1, len(ids) // 25)))
with open(os.path.join(HERE, 'manifest_holdout.tsv'), 'w') as f:
    cols = ['id', 'split', 'family', 'n', 'sha256', 'path', 'source', 'panel']
    f.write('\t'.join(cols) + '\n')
    for r in rows: r['panel'] = int(r['id'] in panel); f.write('\t'.join(str(r[c]) for c in cols) + '\n')
print(len(rows), 'holdout inputs;', sum(r['panel'] for r in rows), 'in panel')
