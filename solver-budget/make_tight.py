#!/usr/bin/env python3
"""Make 'ultratight' instances: B := cost of the cheapest order found by a long cost-only
run of the solver (SB_MODE=costmin, different seed). That order is checked with the
unmodified scorer, so each output instance is certified feasible with B equal to a
strong (not proven optimal) cost.
usage: make_tight.py --bin SB --scorer SCORER --out DIR --time 20 INSTANCE...
"""
import argparse, os, subprocess, sys
ap = argparse.ArgumentParser()
ap.add_argument("--bin", required=True); ap.add_argument("--scorer", required=True)
ap.add_argument("--out", required=True); ap.add_argument("--time", default="20")
ap.add_argument("inst", nargs="+")
a = ap.parse_args()
os.makedirs(a.out, exist_ok=True)
for inst in a.inst:
    tag = os.path.basename(inst).replace(".in", "")
    order = os.path.join(a.out, tag + ".certificate")
    env = dict(os.environ, SB_MODE="costmin", SB_TIME=a.time, SB_SEED="999")
    with open(inst, "rb") as fi, open(order, "wb") as fo:
        subprocess.run([a.bin], stdin=fi, stdout=fo, env=env, check=True)
    txt = open(inst).read()
    first, rest = txt.split("\n", 1)
    n, L0, B = first.split()
    tmp = os.path.join(a.out, tag + ".probe.in")
    open(tmp, "w").write(f"{n} {L0} {10**15}\n{rest}")
    r = subprocess.run([a.scorer, tmp, order], capture_output=True, text=True)
    os.remove(tmp)
    cost = int(r.stdout.split("cost: ")[1].split(" /")[0])
    newB = min(int(B), cost)
    dst = os.path.join(a.out, tag + "_ut.in")
    open(dst, "w").write(f"{n} {L0} {newB}\n{rest}")
    chk = subprocess.run([a.scorer, dst, order], capture_output=True, text=True)
    assert "valid: yes" in chk.stdout, chk.stdout
    print(f"{tag}: planted_B={B} certified_B={newB} ({100*(int(B)-newB)/int(B):.3f}% lower)", flush=True)
