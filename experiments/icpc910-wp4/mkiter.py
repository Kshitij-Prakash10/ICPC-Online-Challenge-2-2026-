#!/usr/bin/env python3
"""Add a one-line SA throughput dump (to $W4OUT) to a copy of main.cpp.  mkiter.py SRC DST"""
import sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
old = '''    // short final descent from the incumbent (same for both modes would be redundant for PD)
    State b; b.init(bestOrd);'''
assert s.count(old) == 1
s = s.replace(old, '''    if (const char* fn = getenv("W4OUT")) {
        FILE* f = fopen(fn, "a"); const char* sd = getenv("MERGED_SEED");
        if (f) { fprintf(f, "W4I N=%d B=%lld seed=%s sa0=%.4f sa1=%.4f iter=%lld key=%.8f\\n", N, B, sd ? sd : "default", t0, elapsed(), ITER, bestKey.v); fclose(f); }
    }
''' + old)
open(dst, 'w').write(s)
