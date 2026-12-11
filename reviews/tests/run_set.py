#!/usr/bin/env python3
"""Run one solver over instance files sequentially; record wall time, peak RSS (wait4 ru_maxrss
measured by the evaluator's small native launcher evaluator/measure.cpp, so the Python parent's
own RSS is not inherited into the reading),
exit code, strict output-format check and reference-scorer verdict.  Prints CSV to stdout.

usage: run_set.py --bin SOLVER --scorer SCORER [--env K=V ...] [--label L] [--reps R] FILES...
CSV columns: label,instance,rep,rc,wall_s,peak_mib,format_ok,valid,points,cost,budget,reason
format_ok = stdout is exactly N decimal tokens separated by single spaces + one trailing newline.
"""
import argparse, os, re, subprocess, sys, time, tempfile
ap = argparse.ArgumentParser()
ap.add_argument('--bin', required=True); ap.add_argument('--scorer', required=True)
ap.add_argument('--env', action='append', default=[]); ap.add_argument('--label', default='solver')
ap.add_argument('--reps', type=int, default=1); ap.add_argument('--timeout', type=float, default=20)
ap.add_argument('--measure', default=None,
                help='compiled evaluator/measure.cpp (built into a temp dir when omitted)')
ap.add_argument('files', nargs='+')
A = ap.parse_args()
env = dict(os.environ)
for kv in A.env: k, v = kv.split('=', 1); env[k] = v
tmpd = tempfile.mkdtemp(prefix='runset_')
if A.measure is None:
    A.measure = os.path.join(tmpd, 'measure')
    subprocess.run(['g++', '-O2', '-std=c++17', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'evaluator', 'measure.cpp'), '-o', A.measure], check=True)
print('label,instance,rep,rc,wall_s,peak_mib,format_ok,valid,points,cost,budget,reason', flush=True)
for f in A.files:
    with open(f, 'rb') as fh: n = int(fh.read(64).split()[0])
    for rep in range(A.reps):
        outp = os.path.join(tmpd, 'out'); errp = os.path.join(tmpd, 'err')
        with open(f, 'rb') as fi, open(outp, 'wb') as fo, open(errp, 'wb') as fe:
            t0 = time.perf_counter()
            meta = os.path.join(tmpd, 'meta')
            p = subprocess.Popen([A.measure, A.bin, meta], stdin=fi, stdout=fo, stderr=fe, env=env)
            p.wait()
            wall = time.perf_counter() - t0
        rc, peak_kib = map(int, open(meta).read().split())
        out = open(outp, 'rb').read()
        fmt = re.fullmatch(rb'[0-9]+( [0-9]+)*\n', out) is not None and len(out.split()) == n
        r = subprocess.run([A.scorer, f, outp], capture_output=True, text=True).stdout
        d = dict(l.split(': ', 1) for l in r.splitlines() if ': ' in l)
        cost, bud = (d.get('cost', ' / ').split(' / ') + [''])[:2]
        print(f"{A.label},{f},{rep},{rc},{wall:.3f},{peak_kib/1024:.1f},{int(fmt)},{d.get('valid','?')},{d.get('points','0')},{cost.strip()},{bud.strip()},{d.get('reason','').replace(',',';')}", flush=True)
