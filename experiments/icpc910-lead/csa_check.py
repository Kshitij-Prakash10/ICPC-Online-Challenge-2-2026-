#!/usr/bin/env python3
"""Differential test of fb::costAnneal: builds a checking copy of solver-merged/main.cpp and runs it.

In the copy, every 97th proposal that passes the incremental legality test is also applied to a
copy of the order and compared with fb::evaluate (full recomputation on the original constraints):
structure must hold and the cost must equal C + dC, whether the move is then accepted or rejected.
Every 97th proposal that the incremental test rejects must be structurally invalid in full. The
running order is re-evaluated at the end of each stint.
Usage: csa_check.py WORKDIR input.in [...]   (needs inputs that reach the cost annealer)
"""
import os, re, subprocess, sys
src = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'solver-merged', 'main.cpp')
work = sys.argv[1]; s = open(src).read()
def sub(a, b, n=1):
    global s
    assert s.count(a) == n, (a, s.count(a)); s = s.replace(a, b)
sub('static void costAnneal(double deadline, double cutoff) {', '''static long long ckLegal = 0, ckIllegal = 0, ckBad = 0, ckFalse = 0, ckEnd = 0, ckStints = 0; static ull ckN = 0;
static void ck(const vector<int>& p, int op, int i, int j, ll want, bool legal) {
    if (++ckN % 97) return;
    vector<int> q = p;
    if (op <= 1) swap(q[i], q[j]);
    else if (op == 2) rotate(q.begin() + i, q.begin() + i + 1, q.begin() + j + 1);
    else rotate(q.begin() + i, q.begin() + j, q.begin() + j + 1);
    Eval e = evaluate(q);
    if (legal) { ++ckLegal; if (!e.structural || e.C != want) ++ckBad; }
    else { ++ckIllegal; if (e.structural) ++ckFalse; }
}
static void costAnneal(double deadline, double cutoff) {''')
i = s.index('static void costAnneal('); j = s.index('// Random legal kick'); body = s[i:j]
def b(a, c, n=1):
    global body
    assert body.count(a) == n, (a, body.count(a)); body = body.replace(a, c)
b('if (j > hi[a] || i < lo[b] || des[a][b]) continue;', 'if (j > hi[a] || i < lo[b] || des[a][b]) { ck(p, op, i, j, 0, false); continue; }')
b('if (k < j) continue;', 'if (k < j) { ck(p, op, i, j, 0, false); continue; }')
b('if (j > hi[a]) continue;', 'if (j > hi[a]) { ck(p, op, i, j, 0, false); continue; }')
b('if (k <= j) continue;', 'if (k <= j) { ck(p, op, i, j, 0, false); continue; }')
b('if (i < lo[b]) continue;', 'if (i < lo[b]) { ck(p, op, i, j, 0, false); continue; }')
b('if (k >= i) continue;', 'if (k >= i) { ck(p, op, i, j, 0, false); continue; }')
b('        if (dC > 0 &&', '        ck(p, op, i, j, C + dC, true);\n        if (dC > 0 &&')
b('    tryOrder(bp, "cost-anneal");', '''    { Eval e = evaluate(p); ++ckStints; if (!e.structural || e.C != C) ++ckEnd; }
    fprintf(stderr, "CSACHECK stints=%lld legal=%lld illegal=%lld delta_mismatch=%lld false_illegal=%lld end_mismatch=%lld\\n", ckStints, ckLegal, ckIllegal, ckBad, ckFalse, ckEnd);
    tryOrder(bp, "cost-anneal");''')
s = s[:i] + body + s[j:]
cpp, exe = os.path.join(work, 'csa_check.cpp'), os.path.join(work, 'csa_check')
open(cpp, 'w').write(s)
subprocess.run(['g++', '-O2', '-std=c++17', cpp, '-o', exe], check=True)
bad = 0
for f in sys.argv[2:]:
    r = subprocess.run([exe], stdin=open(f), capture_output=True, text=True, env=dict(os.environ, FB_COSTMIN='1', FB_CSAT='0.4/0.004/0.05/0.8/0.1'))
    last = [l for l in r.stderr.splitlines() if l.startswith('CSACHECK')][-1:]
    print(os.path.basename(f), last[0] if last else 'cost annealer not reached')
    if last: bad += sum(int(x) for x in re.findall(r'(?:delta_mismatch|false_illegal|end_mismatch)=(\d+)', last[0]))
print('TOTAL MISMATCHES', bad); sys.exit(bad > 0)
