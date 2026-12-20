#!/usr/bin/env python3
"""Build a scratch profiling source from the pinned baseline."""
from pathlib import Path
import subprocess
import sys

source = subprocess.check_output(["git", "show", "c34e471:solver-merged/main.cpp"], text=True)
rewrites = (
    ("static double T0g = 0",
     """static ll structuralMoves[OP_N] = {}, improvedBest[OP_N] = {};
static double sampleTimes[OP_N] = {};
static ll samplesTimed[OP_N] = {};
static double T0g = 0"""),
    ("T0g = m / log(2.0);", """fprintf(stderr, "PROFILE H0=%.0f Hest=%.0f Tmedian=%.11g\\n", (double)(Qsum + cur.G), Hest, m);
    vector<double> cuts;
    int nextCut = 1;
    T0g = m / log(2.0);"""),
    ("T = T0g * pow(T1g / T0g, fr);", """T = T0g * pow(T1g / T0g, fr);
            if (nextCut <= 9 && fr >= nextCut * 0.1) {
                cuts.push_back(exp(bestKey.v) * 100 / (Qsum + 100000.0 * (N - 1)));
                nextCut++;
            }"""),
    ("if (!propose(cur, op, mv) || !movFeasible(cur, mv)) continue;\n        ST.leg[op]++;",
     """bool sample = ST.att[op] % 1024 == 0;
        auto profStart = sample ? chrono::steady_clock::now() : chrono::steady_clock::time_point{};
        bool legal = propose(cur, op, mv);
        if (sample) {
            sampleTimes[op] += chrono::duration<double, nano>(chrono::steady_clock::now() - profStart).count();
            ++samplesTimed[op];
        }
        if (!legal) continue;
        ++structuralMoves[op];
        if (!movFeasible(cur, mv)) continue;
        ST.leg[op]++;"""),
    ("if (better(kcur, bestKey)) promote(cur);", "if (better(kcur, bestKey) && promote(cur)) ++improvedBest[op];"),
    ("    descend(b, tEnd + 0.05, max(2000, 30 * N));\n    promote(b);",
     """    const Stats annealing = ST;
    const double before = exp(bestKey.v) * 100 / (Qsum + 100000.0 * (N - 1));
    descend(b, tEnd + 0.05, max(2000, 30 * N));
    promote(b);
    fprintf(stderr, "PROFILE Hbest=%lld before=%.8f after=%.8f cuts=", Qsum + b.G, before,
            exp(bestKey.v) * 100 / (Qsum + 100000.0 * (N - 1)));
    for (double p : cuts) fprintf(stderr, " %.5f", p);
    fputc('\\n', stderr);
    for (int op = 0; op < OP_N; ++op) {
        fprintf(stderr, "OP %s %lld %lld %lld %lld %lld %lld %.0f\\n", OPNAME[op],
                annealing.att[op], structuralMoves[op], annealing.leg[op], annealing.acc[op], annealing.imp[op],
                improvedBest[op], sampleTimes[op] / max(1LL, samplesTimed[op]));
    }"""),
)
for old, new in rewrites:
    assert source.count(old) == 1, old
    source = source.replace(old, new)
Path(sys.argv[1]).write_text(source)
