#!/usr/bin/env python3
"""Shared ICPC910 runner. ALL timed solver runs from every agent go through this script.

It holds one of NSLOTS global CPU slots (fcntl locks in SLOTDIR, shared by all agents) for the
duration of each solver process and pins the process to that slot's core with taskset, so timed
runs never share a core with each other. Core 0 is left for compilers, editors and agents.

Usage:
  run.py --variant NAME=BIN[:K=V,K=V] [--variant ...] --manifest M.tsv [--split screen]
         [--seeds default,1,2] [--tl SECONDS] [--out rows.jsonl] [--match SUBSTR] [--limit K]
Each (input, seed) runs every variant; variant order alternates per job. Rows are appended as
JSON lines: id, family, n, seed, variant, valid, points, cost, budget, gain, risk, wall_s,
cpu_s, maxrss_kib, rc, merged (parsed MERGED_LOG line if the variant sets MERGED_LOG=1).
Seed 'default' runs without MERGED_SEED (the release behaviour).
"""
import argparse, fcntl, json, os, re, subprocess, sys, tempfile, threading, time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SLOTDIR = os.path.join(HERE, 'slots')
CORES = [1, 2, 3]          # one slot per core; core 0 is kept free
SCORER = os.path.join(HERE, 'bin', 'scorer')
MERGED_RE = re.compile(r'MERGED n=\d+ .*')


class Slot:
    def __enter__(self):
        while True:
            for i, core in enumerate(CORES):
                f = open(os.path.join(SLOTDIR, f'slot{i}.lock'), 'w')
                try:
                    fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    self.f, self.core = f, core
                    return self
                except BlockingIOError:
                    f.close()
            time.sleep(0.05)

    def __exit__(self, *a):
        fcntl.flock(self.f, fcntl.LOCK_UN); self.f.close()


def read_manifest(path, split=None):
    rows = []
    with open(path) as f:
        head = f.readline().rstrip('\n').split('\t')
        for line in f:
            r = dict(zip(head, line.rstrip('\n').split('\t')))
            if split and r.get('split') != split:
                continue
            rows.append(r)
    return rows


def score(inp, out):
    r = subprocess.run([SCORER, inp, out], capture_output=True, text=True, timeout=30)
    d = dict(l.split(': ', 1) for l in r.stdout.splitlines() if ': ' in l)
    res = dict(valid=d.get('valid') == 'yes', points=float(d.get('points', 0) or 0))
    if 'cost' in d and '/' in d['cost']:
        c, b = d['cost'].split('/'); res['cost'] = int(c); res['budget'] = int(b)
    for k in ('gain', 'risk'):
        if k in d: res[k] = float(d[k])
    if not res['valid']: res['reason'] = d.get('reason', r.stdout[-200:])
    return res


def run_one(inst, seed, name, binary, env_extra, tl, tmp):
    env = dict(os.environ)
    for k in list(env):
        if k.startswith(('MERGED_', 'SB_', 'ANNEAL_', 'FB_', 'AN_')): del env[k]
    env.update(env_extra)
    if seed != 'default': env['MERGED_SEED'] = str(seed)
    if tl is not None: env['MERGED_TL'] = str(tl)
    out = os.path.join(tmp, f'{name}_{seed}_{inst["id"]}.out')
    err = out + '.err'
    with Slot() as s, open(inst['path'], 'rb') as fi, open(out, 'wb') as fo, open(err, 'wb') as fe:
        t0 = time.monotonic()
        p = subprocess.Popen(['taskset', '-c', str(s.core), binary], stdin=fi, stdout=fo, stderr=fe, env=env)
        try:
            _, status, ru = os.wait4(p.pid, 0)
            rc = os.waitstatus_to_exitcode(status)
        except Exception:
            p.kill(); rc = -999; ru = None
        wall = time.monotonic() - t0
    row = dict(id=inst['id'], family=inst.get('family', ''), n=int(inst.get('n', 0) or 0), seed=seed,
               variant=name, wall_s=round(wall, 4), rc=rc,
               cpu_s=round(ru.ru_utime + ru.ru_stime, 4) if ru else None,
               maxrss_kib=ru.ru_maxrss if ru else None)
    limit = max(5.0, float(env_extra.get('MERGED_TL', tl if tl is not None else 0)) + 0.6)
    if rc == 0 and wall <= limit:
        row.update(score(inst['path'], out))
    else:
        row.update(valid=False, points=0.0, reason='timeout' if wall > limit else f'rc={rc}')
    m = MERGED_RE.search(open(err, errors='replace').read()[-20000:]) if os.path.exists(err) else None
    if m: row['merged'] = m.group(0)
    os.remove(out); os.remove(err)
    return row


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--variant', action='append', required=True)
    ap.add_argument('--manifest', required=True)
    ap.add_argument('--split')
    ap.add_argument('--seeds', default='default')
    ap.add_argument('--tl', type=float)
    ap.add_argument('--out', required=True)
    ap.add_argument('--match')
    ap.add_argument('--limit', type=int)
    ap.add_argument('--workers', type=int, default=len(CORES))
    a = ap.parse_args()
    variants = []
    for v in a.variant:
        name, rest = v.split('=', 1)
        binary, _, envs = rest.partition(':')
        env = dict(kv.split('=', 1) for kv in envs.split(',')) if envs else {}
        variants.append((name, os.path.abspath(binary), env))
    insts = read_manifest(a.manifest, a.split)
    if a.match: insts = [i for i in insts if a.match in i['id']]
    if a.limit: insts = insts[:a.limit]
    seeds = [s if s == 'default' else int(s) for s in a.seeds.split(',')]
    jobs = []
    for k, inst in enumerate(insts):
        for j, seed in enumerate(seeds):
            order = variants if (k + j) % 2 == 0 else variants[::-1]
            for name, b, env in order:
                jobs.append((inst, seed, name, b, env))
    lock = threading.Lock()
    tmp = tempfile.mkdtemp(prefix='icpc910run_')
    with ThreadPoolExecutor(a.workers) as ex, open(a.out, 'a') as fo:
        futs = [ex.submit(run_one, *j, a.tl, tmp) for j in jobs]
        done = 0
        for f in futs:
            r = f.result()
            with lock:
                fo.write(json.dumps(r) + '\n'); fo.flush()
            done += 1
            if not r['valid']:
                print(f'INVALID {r["variant"]} {r["id"]} seed={r["seed"]} {r.get("reason")}', file=sys.stderr)
    print(f'{len(jobs)} runs -> {a.out}', file=sys.stderr)


if __name__ == '__main__':
    main()
