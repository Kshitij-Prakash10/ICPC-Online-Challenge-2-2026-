import sys
src, dst = sys.argv[1], sys.argv[2]
s = open(src).read()
old = """    else runSA(startS, TL, DEFAULT_T1);
    res.feasible = haveBest; res.ord = bestOrd;"""
new = """    else runSA(startS, TL, DEFAULT_T1);
    if (const char* ev = getenv("AN_RPROBE")) {
        double X = atof(ev);
        string line = "MERGED n=" + to_string(N) + " RPROBE";
        Key kb = keyOf(0,0,0);
        { State p0; p0.init(bestOrd); kb = keyOf(p0.G, p0.C, p0.E); }
        char buf[256];
        for (int md = 0; md < 4; md++) {
            rkMode = md < 3 ? md : -1;
            State p; p.init(bestOrd);
            ll c0 = rkCalls, w0 = rkWins, cap0 = rkCap;
            double t0 = elapsed();
            reorderPhase(p, t0 + X, 1LL << 60);
            Key k = keyOf(p.G, p.C, p.E);
            Eval e = evaluate(p.ord);
            bool okv = e.structOk && e.cost <= B && e.cost == p.C && e.G == p.G && e.E == p.E;
            snprintf(buf, sizeof buf, " m%d=%lld/%lld/%.6f/cap%lld/%s", md, rkWins - w0, rkCalls - c0, k.v - kb.v, rkCap - cap0, okv ? "ok" : "BAD");
            line += buf;
            if (md == 3 && okv && better(k, bestKey)) { bestOrd = p.ord; bestKey = k; }
        }
        for (int sm : {3, 6, 12}) {
            rkSegMax = sm;
            State p; p.init(bestOrd);
            ll c0 = rkCalls, w0 = rkWins, cap0 = rkCap;
            double t0 = elapsed();
            for (ll it = 0; ; it++) { if ((it & 3) == 0 && elapsed() > t0 + X) break; randomSegReorder(p); }
            Key k = keyOf(p.G, p.C, p.E);
            Eval e = evaluate(p.ord);
            bool okv = e.structOk && e.cost <= B && e.cost == p.C && e.G == p.G && e.E == p.E;
            snprintf(buf, sizeof buf, " s%d=%lld/%lld/%.6f/cap%lld/%s", sm, rkWins - w0, rkCalls - c0, k.v - kb.v, rkCap - cap0, okv ? "ok" : "BAD");
            line += buf;
        }
        { State p; p.init(bestOrd); Key k1 = keyOf(p.G,p.C,p.E); double t0 = elapsed(); int ni = 0; while (elapsed() < t0 + X) ni += descend(p, t0 + X, 1 << 30); Key k = keyOf(p.G,p.C,p.E); snprintf(buf, sizeof buf, " desc=%d/%.6f", ni, k.v - k1.v); line += buf; }
        { State p; p.init(bestOrd); ll nl = 0, nf = 0, ni = 0, nz = 0; for (int q = 0; q < 2000000; q++) { Mv mv; if (!propose(p, q % OP_N, mv)) continue; nl++; if (!movFeasible(p, mv)) continue; nf++; double d = deltaLog(p.G, mv.dG, mv.dC, mv.dE); ni += d > 1e-12; nz += fabs(d) <= 1e-12; } snprintf(buf, sizeof buf, " mv=%lld/%lld/%lld/%lld C/B=%.6f", nl, nf, ni, nz, (double)p.C / B); line += buf; }
        fprintf(stderr, "%s\\n", line.c_str());
    }
    res.feasible = haveBest; res.ord = bestOrd;"""
assert s.count(old) == 1
s = s.replace(old, new)
open(dst, 'w').write(s)
