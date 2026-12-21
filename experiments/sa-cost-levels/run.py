#!/usr/bin/env python3
# run.py OUTCSV JOBS_FILE [-j 2]; jobs: tag|binary|instpath|seed|ENV=V,ENV=V
import sys, subprocess, time, os, re, concurrent.futures as cf
out, jobs = sys.argv[1], sys.argv[2]
J = int(sys.argv[3]) if len(sys.argv) > 3 else 2
done = set()
if os.path.exists(out):
    for l in open(out):
        p = l.strip().split(',')
        done.add((p[0], p[1], p[2]))
todo = []
for l in open(jobs):
    l = l.strip()
    if not l: continue
    tag, b, inst, seed, envs = (l.split('|') + [''])[:5]
    if (tag, inst, seed) in done: continue
    todo.append((tag, b, inst, seed, envs))
tmp = os.path.dirname(os.path.abspath(out)) + '/tmpout'
os.makedirs(tmp, exist_ok=True)
def run(j):
    tag, b, inst, seed, envs = j
    env = dict(os.environ); env['MERGED_SEED'] = seed
    for kv in envs.split(','):
        if '=' in kv: k, v = kv.split('=', 1); env[k] = v
    of = f"{tmp}/{tag}_{os.path.basename(inst)}_{seed}.out"
    t = time.time()
    with open(inst) as fi, open(of, 'w') as fo:
        er = subprocess.run([b], stdin=fi, stdout=fo, stderr=subprocess.PIPE, env=env, text=True).stderr
    w = time.time() - t
    r = subprocess.run(['/tmp/af/scorer', inst, of], capture_output=True, text=True).stdout
    m = re.search(r'points:\s*([-\d.eE+]+)', r); v = 'valid: yes' in r
    pts = float(m.group(1)) if (m and v) else 0.0
    mc = re.search(r'cost:\s*(\d+)\s*/\s*(\d+)', r); cr = int(mc.group(1))/int(mc.group(2)) if mc else -1
    os.remove(of)
    return f"{tag},{inst},{seed},{pts:.10f},{int(v)},{w:.3f},{cr:.5f},{';'.join(x for x in er.splitlines() if (x.startswith('SACL') or x.startswith('ANNEAL drift')))}\n"
with cf.ThreadPoolExecutor(J) as ex, open(out, 'a') as fo:
    for line in ex.map(run, todo):
        fo.write(line); fo.flush()
