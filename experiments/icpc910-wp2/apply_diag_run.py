# one-line throughput/operator diagnostic in run.py's MERGED format (WP2_DIAG=1; do not combine with MERGED_LOG)
import sys
src,dst=sys.argv[1],sys.argv[2]
s=open(src).read()
def rep(old,new):
    global s
    assert s.count(old)==1,old
    s=s.replace(old,new)
has_rcn = 'proposeRecon' in s
rep('static void applyRaw(','static ll dgApLong=0, dgApBoth=0;\nstatic void applyRaw(')
rep('''    applyRaw(s.ord, mv);
    int l, r;''','''    applyRaw(s.ord, mv);
    if (mv.type == 0 && mv.len > MAXL) { dgApLong++; if (mv.a - mv.t > MAXL) dgApBoth++; }
    int l, r;''')
anchor='''    State b; b.init(bestOrd);
    descend(b, tEnd + 0.05, max(2000, 30 * N));
    promote(b);
'''
blk='''    if (getenv("WP2_DIAG")) {
        double sa = elapsed() - t0; ll att = 0, leg = 0, acc = 0, imp = 0;
        for (int k = 0; k < OP_N; k++) { att += ST.att[k]; leg += ST.leg[k]; acc += ST.acc[k]; imp += ST.imp[k]; }
        fprintf(stderr, "MERGED n=%d wp2 sa_s=%.3f iter=%lld Mit_s=%.3f leg=%.3f acc=%.3f appl_long=%lld appl_both=%lld", N, sa, ITER, ITER / sa / 1e6, leg / max(1.0, (double)att), acc / max(1.0, (double)leg), dgApLong, dgApBoth);
        for (int k = 0; k < OP_N; k++) fprintf(stderr, " %s:%.3f/%.3f/%.4f", OPNAME[k], opW[k], ST.leg[k] / max(1.0, (double)ST.att[k]), ST.imp[k] / max(1.0, (double)ST.att[k]));
        fprintf(stderr, "\\n");
    }
'''
assert s.count(anchor)==1
s=s.replace(anchor,anchor+blk)
open(dst,'w').write(s)
