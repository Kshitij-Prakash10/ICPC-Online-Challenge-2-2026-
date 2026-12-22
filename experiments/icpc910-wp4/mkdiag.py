#!/usr/bin/env python3
"""Make an instrumented copy of solver-merged/main.cpp (W4 diagnostics, never committed as code).

  mkdiag.py SRC DST
The copy records, per SA phase (quarters of the SA time), the final descent and PD, for every
operator: attempts, structurally legal, budget feasible, accepted, true-improving, penalized-
improving, sums of positive / negative true log change, incumbent gain, accepted move distance
and sampled rdtsc cycles per attempt (1 in 16). Output: one write() of all lines to $W4OUT.
"""
import sys

src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
NEWACC = '''        // exp(-30) ~ 1e-13: such moves are rejected without a draw
        bool acc = da >= 0 || (baseRng ? da > -INFINITY && urand() < exp(da / T) : da > -30 * T && urand() < fexp(da / T));
'''
OLDACC = '''        bool acc = da >= 0 || (da > -INFINITY && urand() < exp(da / T));
'''
newsrc = NEWACC in s
if newsrc: s = s.replace(NEWACC, OLDACC)


def rep(old, new, count=1):
    global s
    n = s.count(old)
    if n != count:
        sys.exit(f'pattern found {n} times, expected {count}: {old[:80]!r}')
    s = s.replace(old, new)


rep('#include <bits/stdc++.h>\n', '#include <bits/stdc++.h>\n#include <x86intrin.h>\n#include <fcntl.h>\n#include <unistd.h>\n')

rep('static Stats ST;\n', r'''static Stats ST;
struct DStat { double att = 0, leg = 0, feas = 0, acc = 0, imp = 0, accPen = 0, posTrue = 0, negTrue = 0, posPen = 0,
               incGain = 0, incN = 0, dist = 0, cyc = 0, cycN = 0; };
static const int NPH = 6;   // 0-3 SA quarters, 4 final descent, 5 PD / descend outside SA
static DStat DS[NPH][OP_N];
static int dPh = 5;
static double dPromCyc = 0, dPromN = 0, dCalCyc = 0;
static string dTrace;
static inline void dcyc(DStat& D, ull c0) { ull c = __rdtsc() - c0; if (c < 100000) { D.cyc += c; D.cycN++; } }
static inline double moveDist(const Mv& mv) {
    if (mv.type == 1) return mv.t - mv.a;
    if (mv.type == 2 && mv.t == mv.a) return mv.len;
    return abs(mv.t - mv.a);
}
''')

# descend instrumentation
rep('''        int op = pickOp(); Mv mv; ST.att[op]++;
        if (!propose(s, op, mv) || !movFeasible(s, mv)) { stall++; continue; }
        ST.leg[op]++;
        double d = deltaLog(s.G, mv.dG, mv.dC, mv.dE);
        if (d > 0) { applyMove(s, mv); ST.acc[op]++; ST.imp[op]++; stall = 0; nimp++; }
        else stall++;
''', '''        ull c0 = (ITER & 15) == 0 ? __rdtsc() : 0;
        int op = pickOp(); Mv mv; ST.att[op]++;
        DStat& D = DS[dPh][op]; D.att++;
        bool lg = propose(s, op, mv);
        if (lg) D.leg++;
        if (!lg || !movFeasible(s, mv)) { stall++; if (c0) { dcyc(D, c0); } continue; }
        D.feas++;
        ST.leg[op]++;
        double d = deltaLog(s.G, mv.dG, mv.dC, mv.dE);
        if (d > 0) { applyMove(s, mv); ST.acc[op]++; ST.imp[op]++; stall = 0; nimp++; D.acc++; D.imp++; D.accPen++; D.dist += moveDist(mv); if (isfinite(d)) { D.posTrue += d; D.posPen += d; } }
        else stall++;
        if (c0) { dcyc(D, c0); }
''')

rep('''static void runPD(State cur, double tEnd) {
''', '''static void runPD(State cur, double tEnd) {
    dPh = 5;
''')

# SA calibration timing
rep('''    vector<double> w;
    for (int q = 0; q < 4000 && (int)w.size() < 400; q++) {''', '''    vector<double> w;
    ull cal0 = __rdtsc();
    for (int q = 0; q < 4000 && (int)w.size() < 400; q++) {''')
rep('''    nWorseSamples = w.size();
''', '''    nWorseSamples = w.size(); dCalCyc = __rdtsc() - cal0;
''')

rep('''            lam = driftOn == 1 && fr < DRIFT_END ? (DRIFT_M0 - 1) * (1 - fr / DRIFT_END) / (double)B : 0.0;
        }
        int op = pickOp(); Mv mv; ST.att[op]++;
        if (!propose(cur, op, mv) || !movFeasible(cur, mv)) continue;
        ST.leg[op]++;
        double d = deltaLog(cur.G, mv.dG, mv.dC, mv.dE), da = d - lam * (double)mv.dC;
        if (da < 0) WKC(WK_EXP, 1);
        bool acc = da >= 0 || (da > -INFINITY && urand() < exp(da / T));
        if (!acc) continue;
        applyMove(cur, mv); ST.acc[op]++;
        if (d > 0) ST.imp[op]++;
        if (d > 0) {
            kcur = keyOf(cur.G, cur.C, cur.E);
            if (better(kcur, bestKey)) promote(cur);
        }
    }
''', '''            lam = driftOn == 1 && fr < DRIFT_END ? (DRIFT_M0 - 1) * (1 - fr / DRIFT_END) / (double)B : 0.0;
            dPh = min(3, (int)(fr * 4));
            int slot = (int)(fr * 20);
            if (slot > trSlot) { trSlot = slot; char bf[200]; Key kc = keyOf(cur.G, cur.C, cur.E);
                snprintf(bf, sizeof bf, " %.2f:%.6f:%.6f:%.4f:%.3g", fr, bestKey.v, kc.v, (double)cur.C / B, T); dTrace += bf; }
        }
        ull c0 = (ITER & 15) == 0 ? __rdtsc() : 0;
        int op = pickOp(); Mv mv; ST.att[op]++;
        DStat& D = DS[dPh][op]; D.att++;
        bool lg = propose(cur, op, mv);
        if (lg) D.leg++;
        if (!lg || !movFeasible(cur, mv)) { if (c0) { dcyc(D, c0); } continue; }
        D.feas++;
        ST.leg[op]++;
        double d = deltaLog(cur.G, mv.dG, mv.dC, mv.dE), da = d - lam * (double)mv.dC;
        if (da < 0) WKC(WK_EXP, 1);
        bool acc = da >= 0 || (da > -INFINITY && urand() < exp(da / T));
        if (!acc) { if (c0) { dcyc(D, c0); } continue; }
        applyMove(cur, mv); ST.acc[op]++; D.acc++; D.dist += moveDist(mv);
        if (da > 0) { D.accPen++; if (isfinite(da)) D.posPen += da; }
        if (d > 0) { ST.imp[op]++; D.imp++; if (isfinite(d)) D.posTrue += d; } else D.negTrue += d;
        if (d > 0) {
            kcur = keyOf(cur.G, cur.C, cur.E);
            if (better(kcur, bestKey)) { Key ob = bestKey; ull p0 = __rdtsc(); if (promote(cur)) { D.incN++; if (ob.pos == kcur.pos) D.incGain += kcur.v - ob.v; } dPromCyc += __rdtsc() - p0; dPromN++; }
        }
        if (c0) { dcyc(D, c0); }
    }
''')
rep('''    double t0 = elapsed(), T = T0g, lam = 0, dSum = 0; ll dN = 0; const ll c0 = cur.C;''',
    '''    double t0 = elapsed(), T = T0g, lam = 0, dSum = 0; ll dN = 0; const ll c0 = cur.C; int trSlot = -1; ull tsc0 = __rdtsc(); double el0 = elapsed(); dPh = 0;''')
rep('''    // short final descent from the incumbent (same for both modes would be redundant for PD)
    State b; b.init(bestOrd);
    descend(b, tEnd + 0.05, max(2000, 30 * N));
    promote(b);
}''', '''    // short final descent from the incumbent (same for both modes would be redundant for PD)
    double el1 = elapsed(); ull tsc1 = __rdtsc();
    Key kSA = bestKey; double tBestSA = tBest;
    State b; b.init(bestOrd);
    dPh = 4;
    descend(b, tEnd + 0.05, max(2000, 30 * N));
    promote(b);
    if (const char* fn = getenv("W4OUT")) {
        double ghz = (tsc1 - tsc0) / max(1e-9, el1 - el0) * 1e-9;
        string out; char bf[512];
        const char* sd = getenv("MERGED_SEED");
        snprintf(bf, sizeof bf, "W4H N=%d B=%lld L0=%lld seed=%s sa0=%.4f sa1=%.4f ghz=%.4f T0=%.4g drift=%d D=%.4f prom=%.0f promcyc=%.0f calcyc=%.0f keySA=%.8f keyFin=%.8f tBestSA=%.4f tBest=%.4f end=%.4f iter=%lld\\n",
                 N, B, L0, sd ? sd : "default", el0, el1, ghz, T0g, driftOn, driftD, dPromN, dPromCyc, dCalCyc, kSA.v, bestKey.v, tBestSA, tBest, elapsed(), ITER);
        out += bf;
        for (int p = 0; p < NPH; p++) for (int k = 0; k < OP_N; k++) {
            const DStat& D = DS[p][k];
            if (!D.att) continue;
            snprintf(bf, sizeof bf, "W4 N=%d B=%lld seed=%s ph=%d op=%s att=%.0f leg=%.0f feas=%.0f acc=%.0f imp=%.0f accPen=%.0f posTrue=%.6g negTrue=%.6g posPen=%.6g incN=%.0f incGain=%.6g dist=%.0f cyc=%.0f cycN=%.0f\\n",
                     N, B, sd ? sd : "default", p, OPNAME[k], D.att, D.leg, D.feas, D.acc, D.imp, D.accPen, D.posTrue, D.negTrue, D.posPen, D.incN, D.incGain, D.dist, D.cyc, D.cycN);
            out += bf;
        }
        out += "W4T N=" + to_string(N) + " B=" + to_string(B) + " seed=" + (sd ? sd : "default") + dTrace + "\\n";
        int fd = open(fn, O_WRONLY | O_APPEND | O_CREAT, 0644);
        if (fd >= 0) { if (write(fd, out.data(), out.size()) < 0) {} close(fd); }
    }
}''')

if newsrc: s = s.replace(OLDACC, NEWACC)
open(dst, 'w').write(s)
print('ok', dst)
