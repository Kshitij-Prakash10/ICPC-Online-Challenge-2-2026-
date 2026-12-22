#!/usr/bin/env python3
"""Start score vs end score per seed (diag build, W3_SEEDIDX variants s0..s5 and 'best').
  seedtab.py rows.jsonl
"""
import json, re, sys, statistics as st
from collections import defaultdict
rows = [json.loads(l) for f in sys.argv[1:] for l in open(f) if l.strip()]
by = defaultdict(dict)
for r in rows: by[(r['id'], str(r['seed']))][r['variant']] = r
def seeds_of(r):
    m = re.search(r'seeds=(\S+)', r.get('merged', ''))
    out = []
    if m:
        for t in m.group(1).strip(';').split(';'):
            i, ok, cb, pts, ov = t.split(':'); out.append((int(i), int(ok), float(cb), float(pts), float(ov)))
    return out
agree = 0; tot = 0; gaps = []; spread = []
for (iid, seed), v in sorted(by.items()):
    if 'best' not in v: continue
    sd = seeds_of(v['best'])
    line = f'{iid:36s} best={v["best"]["points"]:8.3f} |'
    ends = []
    for i, ok, cb, pts, ov in sd:
        r = v.get(f's{i}')
        if r is None: continue
        okidx = 'seedidx_ok=1' in r.get('merged', '')
        e = r['points'] if okidx else None
        line += f' s{i}:{pts:7.2f}->{e:7.3f}(ov{ov:.2f})' if e is not None else f' s{i}:  infeas'
        if e is not None: ends.append((pts, e, i, ov))
    print(line)
    # distinct starts only (overlap with chosen < 0.999 or the chosen itself)
    if len(ends) >= 2:
        bs = max(ends, key=lambda x: x[0]); be = max(ends, key=lambda x: x[1])
        tot += 1; agree += abs(bs[1] - be[1]) < 1e-9
        others = [e for p, e, i, ov in ends if i != bs[2]]
        gaps.append(bs[1] - st.mean(others)); spread.append(max(e for _, e, _, _ in ends) - min(e for _, e, _, _ in ends))
print(f'inputs with >=2 feasible seeds: {tot}; best-start seed also best end: {agree}')
if gaps: print(f'end(best-start) - mean end(other seeds): mean {st.mean(gaps):+.4f}, median {st.median(gaps):+.4f}; end spread mean {st.mean(spread):.4f}')
