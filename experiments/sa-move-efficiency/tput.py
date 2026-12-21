#!/usr/bin/env python3
"""tput.py file: per instance and binary, SA proposals/s, structurally legal rate, legal (incl.
budget) rate, legal proposals/s and accepted/s from the ANSTATS lines."""
import sys, re
rows = {}
for line in open(sys.argv[1]):
    p = line.split()
    if len(p) < 3: continue
    b, inst = p[0], p[1]
    m = dict(re.findall(r'(\w+)=([-\d.]+)', line))
    t = float(m['sa_t']) if 'sa_t' in m else 4.4 - float(m['sa_start'])   # SA wall time (default TL)
    att = float(m.get('att', m.get('tot_att')))
    rows.setdefault(inst, {})[b] = (att / t / 1e6, float(m['struct']), float(m['legal']), att * float(m['legal']) / t / 1e6, att * float(m['acc']) / t / 1e6)
bins = sorted({b for v in rows.values() for b in v})
print("| instance | " + " | ".join(f"{b} Mprop/s | {b} struct | {b} legal | {b} Mlegal/s | {b} Macc/s" for b in bins) + " |")
print("|---" * (1 + 5 * len(bins)) + "|")
for inst in sorted(rows):
    print(f"| {inst} | " + " | ".join(" | ".join(f"{x:.2f}" for x in rows[inst].get(b, (0,) * 5)) for b in bins) + " |")
