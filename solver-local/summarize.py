#!/usr/bin/env python3
"""usage: summarize.py CSV BASELINE_CONFIG  -> per-config and per-family summary,
paired against the baseline config (same instances)."""
import csv, sys, collections
rows = list(csv.DictReader(open(sys.argv[1])))
basecfg = sys.argv[2]
by = collections.defaultdict(dict)
for r in rows:
    by[r["config"]][r["inst"]] = r
cfgs = list(dict.fromkeys(r["config"] for r in rows))
fams = sorted({i.split("_")[0] for i in by[basecfg]})
print(f"{'config':10s} {'n':>4s} {'valid':>5s} {'total':>10s} {'d_vs_base':>10s} {'wins':>4s} {'loss':>4s} {'maxgain':>9s} {'maxloss':>9s} {'maxwall':>7s} {'meanwall':>8s}  per-family totals")
for c in cfgs:
    d = by[c]
    common = [i for i in d if i in by[basecfg]]
    tot = sum(float(d[i]["points"]) for i in common)
    diffs = [float(d[i]["points"]) - float(by[basecfg][i]["points"]) for i in common]
    walls = [float(d[i]["wall"]) for i in common]
    fam = {f: sum(float(d[i]["points"]) for i in common if i.startswith(f + "_")) for f in fams}
    print(f"{c:10s} {len(common):4d} {sum(int(d[i]['valid']) for i in common):5d} {tot:10.4f} {sum(diffs):10.4f} "
          f"{sum(x > 1e-9 for x in diffs):4d} {sum(x < -1e-9 for x in diffs):4d} {max(diffs):9.4f} {min(diffs):9.4f} "
          f"{max(walls):7.3f} {sum(walls)/len(walls):8.3f}  " + " ".join(f"{f}={v:.3f}" for f, v in fam.items()))
