#!/usr/bin/env python3
"""Deterministic-mode check: run each instance twice with MERGED_DETERMINISTIC=1 and report
identical output, wall time and peak RSS of each run, and validity (unmodified scorer)."""
import os, subprocess, sys, time, resource
binp, scorer = sys.argv[1], sys.argv[2]
for inst in sys.argv[3:]:
    outs, walls, rss = [], [], []
    for r in range(2):
        env = dict(os.environ, MERGED_DETERMINISTIC='1')
        t0 = time.perf_counter()
        with open(inst, 'rb') as fi:
            p = subprocess.Popen([binp], stdin=fi, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=env)
            out = p.stdout.read(); _, status, ru = os.wait4(p.pid, 0)
        walls.append(time.perf_counter() - t0); rss.append(ru.ru_maxrss); outs.append(out)
    path = f'/tmp/af/det_{os.getpid()}.out'
    open(path, 'wb').write(outs[0])
    v = subprocess.run([scorer, inst, path], capture_output=True, text=True).stdout.splitlines()[0]
    print(f"{os.path.basename(inst)} {'same' if outs[0] == outs[1] else 'DIFF'} wall={walls[0]:.3f}/{walls[1]:.3f} "
          f"rss_kb={rss[0]}/{rss[1]} {v}", flush=True)
