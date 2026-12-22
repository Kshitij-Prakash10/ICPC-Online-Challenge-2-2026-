#!/usr/bin/env python3
"""Build a diagnostic copy of solver-merged/main.cpp (never committed as solver code).

  mkdiag.py SRC OUT
Adds, behind env flags, information appended to the MERGED_LOG line (run.py keeps only that line):
  W3_SEEDLOG=1   per collected seed: idx:structOk:C/B:points:adjacency-overlap-with-chosen-start
  W3_SEEDIDX=k   start the SA from seed k of an::run's list instead of the best feasible one
  W3_TRACE=1     SA start points, current/best points at fractions .02 .05 .1 .2 .4 .6 .8, end
Anchors are exact strings of the source; each must occur exactly once.
"""
import sys
src, out = sys.argv[1], sys.argv[2]
s = open(src).read()

def rep(old, new):
    global s
    if s.count(old) != 1:
        sys.exit(f'anchor not found exactly once: {old[:60]!r}')
    s = s.replace(old, new)

rep('static ll nPromote = 0;\n', r'''static ll nPromote = 0;
static string w3log;
static double w3ptsK(const Key& k) { double U = Qsum / 1000.0 + 100.0 * (N - 1); return k.pos ? exp(k.v) * 100.0 / (1000.0 * U) : 0.0; }
static double w3pts(ll G, ll C, ll E) { return w3ptsK(keyOf(G, C, E)); }
static void w3add(const char* fmt, ...) { char b[512]; va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap); w3log += b; }
''')

# seed log / forced seed index, right after the seed selection loop
rep('''    while (!haveStart && elapsed() < TL) {''', r'''    if (envFlag("W3_SEEDLOG")) {
        vector<char> adj((size_t)N * N, 0);
        if (haveStart) for (int k = 0; k + 1 < N; k++) adj[startS.ord[k] * N + startS.ord[k + 1]] = 1;
        w3add(" nextra=%zu seeds=", extraSeeds.size());
        for (size_t i = 0; i < seeds.size(); i++) {
            Eval e = evaluate(seeds[i]); int ov = 0;
            for (int k = 0; k + 1 < N; k++) ov += adj[seeds[i][k] * N + seeds[i][k + 1]];
            w3add("%zu:%d:%.4f:%.4f:%.3f;", i, (int)e.structOk, (double)e.cost / B, e.structOk && e.cost <= B ? w3pts(e.G, e.cost, e.E) : 0.0, (double)ov / max(1, N - 1));
        }
    }
    if (const char* ev2 = getenv("W3_SEEDIDX")) {
        size_t k = atoi(ev2);
        if (k < seeds.size()) {
            Eval e = evaluate(seeds[k]);
            if (e.structOk && e.cost <= B) { startS.init(seeds[k]); startKey = keyOf(startS.G, startS.C, startS.E); haveStart = true; w3add(" seedidx_ok=1"); }
            else w3add(" seedidx_ok=0");
        } else w3add(" seedidx_ok=-1");
    }
    while (!haveStart && elapsed() < TL) {''')

rep('''    T0g = m / log(2.0); T1g = T0g * t1frac;
''', r'''    T0g = m / log(2.0); T1g = T0g * t1frac;
    static const double W3CK[7] = {0.02, 0.05, 0.1, 0.2, 0.4, 0.6, 0.8}; int w3ck = 0; bool w3tr = envFlag("W3_TRACE");
    if (w3tr) w3add(" sa_t0=%.3f start=%.4f tr=", elapsed(), w3pts(cur.G, cur.C, cur.E));
''')
SV = 's' if 'auto anneal = [&](State& s' in s else 'cur'
rep('''            T = T0g * pow(T1g / T0g, fr);
''', (r'''            T = T0g * pow(T1g / T0g, fr);
            if (w3tr && w3ck < 7 && fr >= W3CK[w3ck]) { w3add("%.4f/%.4f/%.3f,", w3pts(cur.G, cur.C, cur.E), w3ptsK(bestKey), (double)cur.C / B); w3ck++; }
''').replace('cur.', SV + '.'))
rep('''    if (envFlag("MERGED_LOG")) fprintf(stderr, "ANNEAL drift D=%.4f on=%d\\n", driftD, driftOn);
''', r'''    if (envFlag("MERGED_LOG")) fprintf(stderr, "ANNEAL drift D=%.4f on=%d\n", driftD, driftOn);
    if (w3tr) w3add(" sa_end=%.4f/%.4f D=%.4f on=%d", w3pts(cur.G, cur.C, cur.E), w3ptsK(bestKey), driftD, driftOn);
''' + (r'''    w3add(" pw=%d K=%d", probeWin, 1 + (int)alt.size());
''' if 'probeWin' in s else ''))
rep('''work_s=%.3f det=%d\\n",
                n, (int)f.exact''', r'''work_s=%.3f det=%d",
                n, (int)f.exact''')
rep('''workSeconds(), (int)g_det);
    if (envFlag("MERGED_WORKDUMP"))''', r'''workSeconds(), (int)g_det);
    if (log_) fprintf(stderr, "%s\n", an::w3log.c_str());
    if (envFlag("MERGED_WORKDUMP"))''')
open(out, 'w').write(s)
print('wrote', out)
