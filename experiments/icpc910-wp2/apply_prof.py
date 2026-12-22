# per-operator proposal cost at the final incumbent (WP2_PROF=1): ns per propose() call, legal rate
import sys
src,dst=sys.argv[1],sys.argv[2]
s=open(src).read()
anchor='''    State b; b.init(bestOrd);
    descend(b, tEnd + 0.05, max(2000, 30 * N));
    promote(b);
'''
blk='''    if (getenv("WP2_PROF")) {
        State z; z.init(bestOrd);
        fprintf(stderr, "PROF n=%d", N);
        for (int op = 0; op < OP_N; op++) {
            auto t0p = chrono::steady_clock::now(); ll lg = 0; Mv mv;
            for (int q = 0; q < 300000; q++) lg += propose(z, op, mv);
            double ns = chrono::duration<double>(chrono::steady_clock::now() - t0p).count() / 300000 * 1e9;
            fprintf(stderr, " %s:%.0fns/%.2f", OPNAME[op], ns, lg / 300000.0);
        }
        { auto t0p = chrono::steady_clock::now(); ll n = 0; Mv mv; State w = z;
          for (int q = 0; q < 300000; q++) { int op = pickOp(); if (propose(w, op, mv) && movFeasible(w, mv)) { double d = deltaLog(w.G, mv.dG, mv.dC, mv.dE); if (d >= 0) { applyMove(w, mv); n++; } } }
          fprintf(stderr, " mixed:%.0fns", chrono::duration<double>(chrono::steady_clock::now() - t0p).count() / 300000 * 1e9); }
        fprintf(stderr, "\\n");
    }
'''
assert s.count(anchor)==1
s=s.replace(anchor,anchor+blk)
open(dst,'w').write(s)
