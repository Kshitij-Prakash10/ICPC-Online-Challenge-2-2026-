#!/usr/bin/env python3
"""Sequential benchmark: solver configs x generated instances, scored by the
unmodified reference scorer. One solver process at a time.

usage: bench.py BIN_DIR INST_DIR OUT_CSV CONFIG [CONFIG...]
CONFIG = name:VAR=val,VAR=val   e.g.  ins:LOCAL_MAXBLK=1,LOCAL_RESTART=0
INST_DIR holds *.in (and optional *.pl planted orders, scored as reference).
"""
import csv, glob, os, subprocess, sys, time

bindir, idir, outcsv = sys.argv[1:4]
configs = []
for c in sys.argv[4:]:
    name, _, kv = c.partition(":")
    configs.append((name, dict(x.split("=") for x in kv.split(",") if x)))
insts = sorted(glob.glob(os.path.join(idir, "*.in")))
scorer = os.path.join(bindir, "scorer")

def score(inst, out):
    sc = subprocess.run([scorer, inst, out], capture_output=True, text=True).stdout
    return ("valid: yes" in sc), float(sc.split("points:")[1].split()[0])

rows = []
for inst in insts:
    base = os.path.basename(inst)[:-3]
    pl = inst[:-3] + ".pl"
    if os.path.exists(pl):
        v, p = score(inst, pl)
        rows.append(dict(inst=base, config="planted", valid=int(v), points=p, wall=0.0))
    for name, env in configs:
        out = os.path.join(bindir, "bench_out.txt")
        t = time.perf_counter()
        subprocess.run([os.path.join(bindir, "solver")], stdin=open(inst), stdout=open(out, "w"),
                       env=dict(os.environ, **env), check=True)
        wall = time.perf_counter() - t
        v, p = score(inst, out)
        rows.append(dict(inst=base, config=name, valid=int(v), points=p, wall=wall))
        print(f"{base:22s} {name:10s} valid={int(v)} points={p:12.6f} wall={wall:6.3f}", flush=True)
with open(outcsv, "w", newline="") as f:
    wr = csv.DictWriter(f, fieldnames=["inst", "config", "valid", "points", "wall"])
    wr.writeheader(); wr.writerows(rows)
