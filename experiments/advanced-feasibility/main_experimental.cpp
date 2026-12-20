// ICPC Online Challenge 2 (2026), Problem A -- Multi-Agent Collaboration Routing.
// MERGED SOLVER (C++17): one instance on stdin, N space-separated 1-based IDs on stdout.
//
// Built from the three agent solvers in this repository:
//   namespace fb  <- solver-budget/main.cpp  (feasibility front end: window tightening, EDF,
//                    Smith, admissible pair bound, bound-guided and closure greedy, cost repair
//                    with block moves + window DP + chosen-slot DP, cost ILS;
//                    exhaustive search for N <= 9)
//   namespace an  <- solver-anneal/main.cpp  (seed constructors incl. Sidney-style look-ahead,
//                    cost repair, calibrated simulated annealing on the exact log score)
// solver-local/test_moves.cpp remains the reference differential move test.
//
// Pipeline:
//   1. parse once into a shared Instance; both namespaces copy their model from it and share the clock
//   2. fb: exact answer for N <= 9; otherwise run the feasibility portfolio until a
//      budget-feasible order exists (or the cutoff), keeping best-feasible and cheapest
//   3. an: own constructors + fb's best/cheapest as extra seeds; cost repair if still needed;
//      simulated annealing from the best feasible seed until the cutoff
//   4. print the best order that passes an independent full re-verification
//      (best of fb and an); if no budget-feasible order was found, print the cheapest
//      structurally valid order (scores 0, reported on stderr)
//
// Environment overrides (testing only; defaults are the contest settings):
//   MERGED_TL=<s>     search cutoff since process start (default 4.4; SB_TIME is an alias)
//   SB_NOEXACT=1      skip the exhaustive N <= 9 path (tests the heuristic pipeline)
//   MERGED_SEED=<n>   RNG seed for both phases
//   MERGED_LOG=1      one summary line on stderr (SB_LOG is an alias)
//   SB_NOIMPROVE=1    stop once the feasibility front end has a feasible order (test harness)
//   MERGED_NOFB=1     skip the fb feasibility front end (ablation)
//   ANNEAL_MODE=pd    perturb-and-descend instead of SA (ablation)
//   MERGED_DETERMINISTIC=1  measure every deadline in fitted work-seconds instead of wall time:
//                     same input + seed -> same output; wall-clock safety stop at TL + 0.15 s
//                     (MERGED_HARD_WALL=<s> overrides; MERGED_TIME_SCALE=<x> scales the work clock)
//   MERGED_WORKDUMP=1 print the per-category work counters on stderr (calibration)
//   SB_SELFTEST=1 (N<=8), SB_MOVETEST=<iters>, ANNEAL_SELFTEST=1: built-in differential tests (stderr)
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
typedef unsigned long long ull;

static vector<char> g_input;

// ---------------------------------------------------------------- work clock
// Every inner loop that matters for run time adds an operation count to g_ops. In the default
// mode the clocks below ignore it and read the wall clock. With MERGED_DETERMINISTIC=1 they
// return g_ops / g_opsPerSec instead, so the same input and seed always take the same path and
// print the same order on any machine. A wall-clock safety stop (g_hardWall) still ends the
// search on a slow machine; only a run that reaches it loses reproducibility.
// Work categories. The cost of one unit of category c, in picoseconds, is
// DET_PS[c] + DET_PS_N[c] * N / 500. They were fitted by non-negative least squares on
// wall-clock runs on the reference container, on top of a small floor per category so that no
// loop can run without advancing the clock, then scaled up so the fastest-running instance seen
// still ends within the cutoff (fit and residuals: solver-merged/RESULTS.md).
enum { WK_BUILD, WK_FB_EVAL, WK_FB_EDF, WK_SLACK, WK_GREEDY_SLOT, WK_CLOSURE, WK_LOAD,
       WK_SWEEP_CALL, WK_SWEEP_STEP, WK_DP_STATES, WK_SLOT_PICK, WK_AN_EVAL, WK_AN_EDF,
       WK_LOOKAHEAD, WK_MOVE_SCAN, WK_MOVE_APPLY, WK_PROPOSE, WK_PARSE, WK_DP_LIVE, WK_LEGAL, WK_EXP, WK_FLOW, WK_NCAT };
static ull g_cnt[WK_NCAT];
static const ull DET_PS[WK_NCAT] = {1172, 1172, 1758, 352, 352, 27727, 1172, 16127, 352, 35, 43833,
                                    1172, 1758, 1700752, 323, 586, 13010, 3630, 6246, 92038, 2344, 8000};
static const ull DET_PS_N[WK_NCAT] = {0, 0, 0, 0, 0, 0, 0, 25177, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static ull g_w[WK_NCAT];
static bool g_det = false;
static double g_timeScale = 1.0, g_hardWall = 1e18;
#define WKC(c, n) (g_cnt[c] += (ull)(n))
static inline double workSeconds() {
    ull ps = 0;
    for (int c = 0; c < WK_NCAT; ++c) ps += g_cnt[c] * g_w[c];
    return (double)ps * 1e-12 * g_timeScale;
}
static inline double clockSince(chrono::steady_clock::time_point t0) {
    double real = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
    if (!g_det) return real;
    if (real > g_hardWall) return 1e9;  // safety stop: every deadline has passed
    return workSeconds();
}

// ---------------------------------------------------------------- shared instance
// The input is parsed once here; both namespaces copy their model from it. Each namespace
// still builds its own structure and keeps its own independent evaluator.
struct Instance {
    int N = 0, M = 0;
    ll L0 = 0, B = 0;
    vector<ll> Q, O, W, PO;           // Q in thousandths; O, p_in, p_out
    vector<int> S, R;                 // N*N thousandths, row-major
    vector<pair<int,int>> edges;      // 0-based
    vector<int> lo, hi;               // original windows, 0-based slots
};
static Instance g_inst;
namespace parse {
static const vector<char>* bufp;
#define buf (*bufp)
static size_t bp = 0;
static inline void skipws() { while (bp < buf.size() && isspace((unsigned char)buf[bp])) ++bp; }
static ll readInt() {
    skipws();
    ll v = 0;
    while (bp < buf.size() && isdigit((unsigned char)buf[bp])) v = v * 10 + (buf[bp++] - '0');
    if (bp < buf.size() && buf[bp] == '.') { ++bp; while (bp < buf.size() && isdigit((unsigned char)buf[bp])) ++bp; }
    return v;
}
static ll readFixed() {  // real -> thousandths (truncating beyond 3 decimals)
    skipws();
    ll ip = 0;
    while (bp < buf.size() && isdigit((unsigned char)buf[bp])) ip = ip * 10 + (buf[bp++] - '0');
    ll fr = 0; int nd = 0;
    if (bp < buf.size() && buf[bp] == '.') {
        ++bp;
        while (bp < buf.size() && isdigit((unsigned char)buf[bp])) {
            if (nd < 3) { fr = fr * 10 + (buf[bp] - '0'); ++nd; }
            ++bp;
        }
    }
    while (nd < 3) { fr *= 10; ++nd; }
    return ip * 1000 + fr;
}

#undef buf
static void read(const vector<char>& in, Instance& I) {
    bufp = &in; bp = 0;
    I.N = (int)readInt(); I.L0 = readInt(); I.B = readInt();
    int N = I.N;
    I.Q.resize(N); I.O.resize(N); I.W.resize(N); I.PO.resize(N);
    for (int i = 0; i < N; ++i) { I.Q[i] = readFixed(); I.O[i] = readInt(); I.W[i] = readInt(); I.PO[i] = readInt(); }
    I.S.assign((size_t)N * N, 0); I.R.assign((size_t)N * N, 0);
    for (size_t t = 0; t < (size_t)N * N; ++t) I.S[t] = (int)readFixed();
    for (size_t t = 0; t < (size_t)N * N; ++t) I.R[t] = (int)readFixed();
    I.M = (int)readInt();
    I.edges.resize(I.M);
    for (auto& e : I.edges) { e.first = (int)readInt() - 1; e.second = (int)readInt() - 1; }
    I.lo.resize(N); I.hi.resize(N);
    for (int i = 0; i < N; ++i) { I.lo[i] = (int)readInt() - 1; I.hi[i] = (int)readInt() - 1; }
}
} // namespace parse

namespace fb {
typedef bitset<512> BS;

static chrono::steady_clock::time_point T0;
static inline double elapsed() { return clockSince(T0); }

// ---------------------------------------------------------------- instance
static int N, M;
static ll L0, Bud;
static vector<ll> Qt, O, W, PO;          // Q thousandths; O, p_in, p_out
static vector<int> Sm, Rm;               // N*N thousandths
static vector<pair<int,int>> edges;      // 0-based
static vector<vector<int>> succ, predl;
static vector<int> lo0, hi0, lo, hi;     // original and tightened 0-based windows
static vector<BS> anc, des;
static vector<int> topo;
static ll Qsum = 0, C0 = 0;
static vector<int> smithRank;            // rank in global Smith order
static vector<ll> D;                     // N*N pair penalties d[i][j] = o_i w_j - base(i,j)
static vector<ll> rowDiff0;
static ll rootL;
static mt19937_64 rng(12345);
static long long dpBad = 0;  // DP results rejected by re-verification (should stay 0)

static inline int S(int a, int b) { return (a < 0 || b < 0) ? 0 : Sm[a * N + b]; }
static inline int R(int a, int b) { return (a < 0 || b < 0) ? 0 : Rm[a * N + b]; }

// ---------------------------------------------------------------- evaluation
struct Eval { bool structural = false; ll C = 0, G = 0, E = 0; };
static Eval evaluate(const vector<int>& p) {  // independent check on ORIGINAL constraints
    WKC(1, 2 * N + edges.size());
    Eval e;
    if ((int)p.size() != N) return e;
    vector<int> pos(N, -1);
    for (int k = 0; k < N; ++k) {
        int a = p[k];
        if (a < 0 || a >= N || pos[a] != -1) return e;
        if (k < lo0[a] || k > hi0[a]) return e;
        pos[a] = k;
    }
    for (auto& ed : edges) if (pos[ed.first] >= pos[ed.second]) return e;
    ll ctx = L0, c = 0, g = 0, r = 0;
    for (int k = 0; k < N; ++k) {
        int a = p[k];
        c += W[a] * ctx + PO[a] * O[a];
        ctx += O[a];
        if (k + 1 < N) { g += S(a, p[k + 1]); r += R(a, p[k + 1]); }
    }
    e.structural = true; e.C = c; e.G = g; e.E = r;
    return e;
}
// log-score as (positive-quality flag, value). Compared lexicographically.
static inline pair<int,double> scoreKey(ll G, ll C, ll E) {
    ll H = Qsum + G;
    double v = -(double)C / (double)Bud - 0.002 * (double)E / 1000.0;
    if (H > 0) return {1, log((double)H) + v};
    return {0, v};
}
static double pointsOf(ll G, ll C, ll E) {
    long double U = (long double)Qsum / 1000.0L + 100.0L * (N - 1);
    long double q = U == 0 ? 1 : ((long double)(Qsum + G) / 1000.0L) / U;
    return (double)(100.0L * q * expl(-(long double)C / Bud) * expl(-0.002L * E / 1000.0L));
}

// ---------------------------------------------------------------- incumbents
struct Record { bool has = false; vector<int> p; ll C = 0, G = 0, E = 0; };
static Record best, cheapest;   // best budget-feasible by score; cheapest structural
static double firstFeasibleT = -1; static string firstFeasibleSrc = "none";
static int g_costmin = 0; static double g_tReachB = -1;  // FB_COSTMIN=1: benchmark probe (see run)
static int g_stats = 0;  // FB_STATS=1: one FBSTATS summary line on stderr
static int g_trace = 0;  // FB_TRACE=1: new cheapest orders and constructions; 2: every repair
static bool tryOrder(const vector<int>& p, const char* src) {
    Eval e = evaluate(p);
    if (!e.structural) return false;
    if (g_trace && (g_trace > 1 || !cheapest.has || e.C < cheapest.C || strncmp(src, "repair", 6) != 0))
        fprintf(stderr, "TRACE t=%.4f src=%s C=%lld excess=%.5f%%%s\n", elapsed(), src, e.C,
                100.0 * (double)(e.C - Bud) / (double)Bud, (!cheapest.has || e.C < cheapest.C) ? " NEWMIN" : "");
    if (!cheapest.has || e.C < cheapest.C) { cheapest.has = true; cheapest.p = p; cheapest.C = e.C; cheapest.G = e.G; cheapest.E = e.E; }
    if (e.C > Bud) return false;
    if (g_costmin) { if (g_tReachB < 0) g_tReachB = elapsed(); return false; }  // probe: never stop
    if (firstFeasibleT < 0) { firstFeasibleT = elapsed(); firstFeasibleSrc = src; }
    if (!best.has || scoreKey(e.G, e.C, e.E) > scoreKey(best.G, best.C, best.E)) {
        best.has = true; best.p = p; best.C = e.C; best.G = e.G; best.E = e.E;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- structure
static bool buildStructure() {
    succ.assign(N, {}); predl.assign(N, {});
    vector<int> indeg(N, 0);
    for (auto& e : edges) { succ[e.first].push_back(e.second); predl[e.second].push_back(e.first); indeg[e.second]++; }
    topo.clear();
    vector<int> st;
    for (int i = 0; i < N; ++i) if (!indeg[i]) st.push_back(i);
    while (!st.empty()) {
        int u = st.back(); st.pop_back(); topo.push_back(u);
        for (int v : succ[u]) if (--indeg[v] == 0) st.push_back(v);
    }
    if ((int)topo.size() != N) return false;
    anc.assign(N, BS()); des.assign(N, BS());
    for (int u : topo) for (int v : succ[u]) { anc[v] |= anc[u]; anc[v][u] = 1; }
    for (int t = N - 1; t >= 0; --t) { int u = topo[t]; for (int v : succ[u]) { des[u] |= des[v]; des[u][v] = 1; } }
    lo = lo0; hi = hi0;
    for (int it = 0; it < 4 * N + 4; ++it) {
        bool ch = false;
        for (int u : topo) {
            int c = (int)anc[u].count();
            if (lo[u] < c) { lo[u] = c; ch = true; }
            for (int v : succ[u]) if (lo[v] < lo[u] + 1) { lo[v] = lo[u] + 1; ch = true; }
        }
        for (int t = N - 1; t >= 0; --t) {
            int u = topo[t];
            int c = (int)des[u].count();
            if (hi[u] > N - 1 - c) { hi[u] = N - 1 - c; ch = true; }
            for (int v : succ[u]) if (hi[u] > hi[v] - 1) { hi[u] = hi[v] - 1; ch = true; }
        }
        if (!ch) break;
    }
    for (int i = 0; i < N; ++i) if (lo[i] > hi[i]) return false;
    return true;
}
static inline bool smithLess(int a, int b) {  // o_a/w_a < o_b/w_b, ties by id
    ll x = O[a] * W[b], y = O[b] * W[a];
    if (x != y) return x < y;
    return a < b;
}
static void buildBound() {
    C0 = 0;
    WKC(0, 4 * N * N);
    for (int i = 0; i < N; ++i) C0 += L0 * W[i] + PO[i] * O[i];
    D.assign((size_t)N * N, 0);
    rowDiff0.assign(N, 0);
    rootL = C0;
    for (int i = 0; i < N; ++i) for (int j = i + 1; j < N; ++j) {
        ll ij = O[i] * W[j], ji = O[j] * W[i];
        bool fij = des[i][j] || hi[i] < lo[j];
        bool fji = des[j][i] || hi[j] < lo[i];
        ll base = fij ? ij : (fji ? ji : min(ij, ji));
        rootL += base;
        D[(size_t)i * N + j] = ij - base;
        D[(size_t)j * N + i] = ji - base;
    }
    for (int i = 0; i < N; ++i) { ll s = 0; for (int j = 0; j < N; ++j) if (j != i) s += D[(size_t)i * N + j]; rowDiff0[i] = s; }
}

// EDF completion from a prefix. tie: 0 = id, 1 = smith rank. Returns completability.
static bool edfComplete(const vector<int>& prefix, vector<int>* out, int tie) {
    static vector<int> indeg, placed;
    static vector<vector<int>> bucket;
    WKC(2, 3 * N + edges.size());
    indeg.assign(N, 0); placed.assign(N, 0);
    if ((int)bucket.size() != N + 1) bucket.assign(N + 1, {});
    for (auto& b : bucket) b.clear();
    for (int x : prefix) placed[x] = 1;
    for (auto& e : edges) if (!placed[e.first]) indeg[e.second]++;
    int k = (int)prefix.size();
    typedef pair<ll,int> PK;  // key, id
    priority_queue<PK, vector<PK>, greater<PK>> pq;
    auto key = [&](int x) -> ll { return (ll)hi[x] * 1024 + (tie ? smithRank[x] : x); };
    auto unlock = [&](int x) { if (lo[x] <= k) pq.push({key(x), x}); else bucket[lo[x]].push_back(x); };
    for (int i = 0; i < N; ++i) if (!placed[i] && indeg[i] == 0) unlock(i);
    if (out) { *out = prefix; out->reserve(N); }
    for (; k < N; ++k) {
        for (int x : bucket[k]) pq.push({key(x), x});
        bucket[k].clear();
        if (pq.empty()) return false;
        int x = pq.top().second; pq.pop();
        if (hi[x] < k) return false;
        if (out) out->push_back(x);
        for (int v : succ[x]) if (--indeg[v] == 0) {
            if (lo[v] <= k + 1) pq.push({key(v), v}); else bucket[lo[v]].push_back(v);
        }
    }
    return true;
}

// Saturated-slot filter: returns d* (max admissible deadline) or -1 if dead; N if no saturation.
static int slackFilter(const BS& placed, int k, vector<int>& cnt) {
    WKC(3, 2 * N);
    cnt.assign(N, 0);
    for (int i = 0; i < N; ++i) if (!placed[i]) { if (hi[i] < k) return -1; cnt[hi[i]]++; }
    int cum = 0, dstar = N;
    for (int d = k; d < N; ++d) {
        cum += cnt[d];
        int sl = d - k + 1 - cum;
        if (sl < 0) return -1;
        if (sl == 0 && dstar == N) dstar = d;
    }
    return dstar;
}

// ---------------------------------------------------------------- greedy construction
// variant 0: (rowDiff, hi, id); 1: rowDiff + score-aware tie; 2: noisy rowDiff
static bool greedyConstruct(int variant, bool prune, vector<int>& out, double noise) {
    vector<int> seq; seq.reserve(N);
    BS placed;
    vector<ll> rd = rowDiff0;
    ll L = rootL;
    vector<int> cnt;
    ll G = 0;
    vector<pair<double,int>> cand;
    for (int k = 0; k < N; ++k) {
        WKC(4, 4 * N);
        int dstar = slackFilter(placed, k, cnt);
        if (dstar < 0) return false;
        cand.clear();
        int minHi = INT_MAX;
        for (int x = 0; x < N; ++x) {
            if (placed[x] || lo[x] > k) continue;
            if ((anc[x] & placed) != anc[x]) continue;
            minHi = min(minHi, hi[x]);
            if (hi[x] > dstar) continue;
            double kk = (double)rd[x];
            if (variant == 1) {
                int prev = seq.empty() ? -1 : seq.back();
                double H = max(1.0, (double)(Qsum + G) + 50000.0 * (N - 1 - k));
                kk = (double)rd[x] / (double)Bud - (double)S(prev, x) / H + 0.002 * R(prev, x) / 1000.0;
            } else if (variant == 2) {
                uniform_real_distribution<double> U(1.0 - noise, 1.0 + noise);
                kk = (double)rd[x] * U(rng);
            }
            cand.push_back({kk, x});
        }
        sort(cand.begin(), cand.end(), [&](const pair<double,int>& a, const pair<double,int>& b) {
            if (a.first != b.first) return a.first < b.first;
            if (hi[a.second] != hi[b.second]) return hi[a.second] < hi[b.second];
            return a.second < b.second;
        });
        int chosen = -1;
        for (auto& c : cand) {
            int x = c.second;
            if (prune && L + rd[x] > Bud) continue;
            if (hi[x] != minHi) {
                seq.push_back(x);
                bool ok = edfComplete(seq, nullptr, 0);
                seq.pop_back();
                if (!ok) continue;
            }
            chosen = x; break;
        }
        if (chosen < 0) {  // budget-dead prefix: finish structurally for the cheapest record
            vector<int> full;
            if (edfComplete(seq, &full, 1)) tryOrder(full, "greedy-edf-tail");
            return false;
        }
        int x = chosen;
        if (!seq.empty()) G += S(seq.back(), x);
        L += rd[x];
        seq.push_back(x); placed[x] = 1;
        const ll* col = &D[0];
        for (int y = 0; y < N; ++y) if (!placed[y]) rd[y] -= col[(size_t)y * N + x];
    }
    out = seq;
    return true;
}

// ---------------------------------------------------------------- minimum-density initial set
// Max-weight closure by Dinic max flow on the residual precedence DAG. For a ratio lambda = a/b,
// node i gets weight a*W_i - b*O_i; the maximal-value closed set S has value > 0 iff some
// ancestor-closed set has O(S)/W(S) < a/b. Dinkelbach iteration on lambda converges to the
// minimum-ratio initial set (Sidney's first module of the residual instance); the source side of
// the final cut is the inclusion-minimal optimal closure. Precedence among unplaced agents only
// needs the direct edges: an unplaced ancestor is reached through unplaced agents, because the
// placed set is always ancestor-closed.
namespace mcf {
struct E { int to; ll cap; };
static vector<E> es; static vector<vector<int>> g; static vector<int> lvl, itp, qu;
static int nn;
static void init(int n) { nn = n; es.clear(); if ((int)g.size() < n) g.resize(n); for (int i = 0; i < n; ++i) g[i].clear(); }
static void add(int u, int v, ll c) { g[u].push_back((int)es.size()); es.push_back({v, c}); g[v].push_back((int)es.size()); es.push_back({u, 0}); }
static bool bfs(int s, int t) {
    lvl.assign(nn, -1); qu.clear(); qu.push_back(s); lvl[s] = 0;
    for (size_t h = 0; h < qu.size(); ++h) {
        int u = qu[h]; WKC(WK_FLOW, 1 + g[u].size());
        for (int id : g[u]) if (es[id].cap > 0 && lvl[es[id].to] < 0) { lvl[es[id].to] = lvl[u] + 1; qu.push_back(es[id].to); }
    }
    return lvl[t] >= 0;
}
static ll dfs(int u, int t, ll f) {
    if (u == t) return f;
    for (int& i = itp[u]; i < (int)g[u].size(); ++i) {
        WKC(WK_FLOW, 1);
        E& e = es[g[u][i]];
        if (e.cap > 0 && lvl[e.to] == lvl[u] + 1) {
            ll d = dfs(e.to, t, min(f, e.cap));
            if (d > 0) { e.cap -= d; es[g[u][i] ^ 1].cap += d; return d; }
        }
    }
    return 0;
}
static ll maxflow(int s, int t) {
    ll fl = 0;
    while (bfs(s, t)) { itp.assign(nn, 0); ll f; while ((f = dfs(s, t, LLONG_MAX)) > 0) fl += f; }
    return fl;
}
} // namespace mcf

static long long g_flowCalls = 0, g_sidneyImproved = 0;
// Improve (bo, bw, A) to the minimum-ratio closed subset of `unpl` (Dinkelbach). Optional
// per-agent multiplicative noise on O (oN) diversifies restarts. Returns iterations run.
static int sidneyRefine(const BS& unpl, ll& bo, ll& bw, BS& A, const vector<ll>* oN) {
    static vector<int> idx, rev;
    idx.assign(N, -1); rev.clear();
    for (int v = unpl._Find_first(); v < N; v = unpl._Find_next(v)) { idx[v] = (int)rev.size(); rev.push_back(v); }
    int u = (int)rev.size();
    if (u == 0) return 0;
    const vector<ll>& OO = oN ? *oN : O;
    static vector<pair<int,int>> sub;
    sub.clear();
    WKC(WK_FLOW, edges.size());
    if (u == N) { for (auto& e : edges) sub.push_back({e.second, e.first}); }
    else {
        for (int i = 0; i < u; ++i) for (int pv : predl[rev[i]]) if (idx[pv] >= 0) sub.push_back({i, idx[pv]});
        for (auto& e : sub) e.first = rev[e.first], e.second = rev[e.second];
    }
    int it = 0;
    for (; it < 30; ++it) {
        int s = u, t = u + 1;
        mcf::init(u + 2);
        WKC(WK_FLOW, 2 * u + sub.size());
        for (auto& e : sub) mcf::add(idx[e.first], idx[e.second], (ll)4e18);
        for (int i = 0; i < u; ++i) {
            int v = rev[i];
            ll w = bo * W[v] - bw * OO[v];
            if (w > 0) mcf::add(s, i, w); else if (w < 0) mcf::add(i, t, -w);
        }
        ++g_flowCalls;
        mcf::maxflow(s, t);
        mcf::bfs(s, t);  // residual reachability from s = minimal max-weight closure
        BS S; ll so = 0, sw = 0;
        for (int i = 0; i < u; ++i) if (mcf::lvl[i] >= 0) { int v = rev[i]; S[v] = 1; so += OO[v]; sw += W[v]; }
        if (S.none() || (__int128)so * bw >= (__int128)bo * sw) break;   // no strictly better set
        bo = so; bw = sw; A = S; ++g_sidneyImproved;
    }
    return it;
}

// Choose the next target group among unplaced agents.
//   mode 0: closure A(v) of each v + ONE level of ratio-lowering ready successors (baseline)
//   mode 1: as 0, but the successor extension is repeated to a fixpoint (unlock chains)
//   mode 2: exact minimum-ratio initial set (Dinkelbach + min cut), started from the best
//           ready singleton
//   mode 3: mode 1, then refined by Dinkelbach (exact, warm-started)
static int g_cgMode = 1;
static BS chooseTarget(const BS& placed, double noise, int mode, const vector<ll>* oN) {
    BS unpl = ~placed;
    for (int v = N; v < 512; ++v) unpl[v] = 0;
    ll bo = -1, bw = 1; BS bestA;
    const vector<ll>& OO = oN ? *oN : O;
    if (mode == 2) {
        for (int v = unpl._Find_first(); v < N; v = unpl._Find_next(v)) {
            if ((anc[v] & unpl).any()) continue;
            if (bo < 0 || (__int128)OO[v] * bw < (__int128)bo * W[v]) { bo = OO[v]; bw = W[v]; bestA.reset(); bestA[v] = 1; }
        }
        sidneyRefine(unpl, bo, bw, bestA, oN);
        return bestA;
    }
    static vector<int> ext;
    uniform_real_distribution<double> U(1.0 - noise, 1.0 + noise);
    for (int v = 0; v < N; ++v) {
        if (placed[v]) continue;
        BS A = anc[v] & unpl; A[v] = 1;
        WKC(5, 16 + 2 * A.count());
        ll ao = 0, aw = 0;
        for (int y = A._Find_first(); y < N; y = A._Find_next(y)) { ao += OO[y]; aw += W[y]; }
        // extend by agents that become ready after A and lower the ratio
        bool grew = true;
        while (grew) {
            grew = false;
            ext.clear();
            for (int y = A._Find_first(); y < N; y = A._Find_next(y))
                for (int c : succ[y])
                    if (!placed[c] && !A[c] && (anc[c] & unpl & ~A).none()) ext.push_back(c);
            WKC(5, 4 + ext.size());
            sort(ext.begin(), ext.end());
            ext.erase(unique(ext.begin(), ext.end()), ext.end());
            sort(ext.begin(), ext.end(), [&](int a, int b) {
                ll x = OO[a] * W[b], y = OO[b] * W[a];
                return x != y ? x < y : a < b;
            });
            for (int y : ext) if (OO[y] * aw < ao * W[y]) { A[y] = 1; ao += OO[y]; aw += W[y]; grew = true; }
            if (mode == 0) break;
        }
        if (noise > 0 && !oN) ao = (ll)(ao * U(rng));
        if (bo < 0 || (__int128)ao * bw < (__int128)bo * aw) { bo = ao; bw = aw; bestA = A; }
    }
    if (mode == 3) sidneyRefine(unpl, bo, bw, bestA, oN);
    return bestA;
}

// Closure-ratio (Sidney-style) greedy: repeatedly pick the unplaced agent v whose unplaced
// ancestor closure A(v), greedily extended by successors that lower the ratio, has the
// smallest O(A)/W(A); schedule A first (Smith order inside), guarded by the slack filter,
// the admissible bound and the EDF prefix oracle.
static bool closureGreedy(bool prune, vector<int>& out, double noise, double deadline = 1e18, int mode = -1) {
    if (mode < 0) mode = g_cgMode;
    vector<int> seq; seq.reserve(N);
    BS placed, target;
    vector<ll> rd = rowDiff0;
    ll L = rootL;
    vector<int> cnt;
    vector<pair<ll,int>> cand;
    vector<ll> oN;  // exact modes take their noise as a per-call perturbation of O
    if (noise > 0 && mode >= 2) {
        uniform_real_distribution<double> U(1.0 - noise, 1.0 + noise);
        oN.resize(N);
        for (int i = 0; i < N; ++i) oN[i] = (ll)llround(O[i] * U(rng));
    }
    for (int k = 0; k < N; ++k) {
        WKC(4, 4 * N);
        if (elapsed() > deadline) return false;
        int dstar = slackFilter(placed, k, cnt);
        if (dstar < 0) return false;
        if ((target & ~placed).none()) target = chooseTarget(placed, noise, mode, oN.empty() ? nullptr : &oN);
        cand.clear();
        int minHi = INT_MAX;
        for (int x = 0; x < N; ++x) {
            if (placed[x] || lo[x] > k) continue;
            if ((anc[x] & placed) != anc[x]) continue;
            minHi = min(minHi, hi[x]);
            if (hi[x] > dstar) continue;
            // in-target first (Smith order), then others by bound increase
            ll key = target[x] ? (ll)smithRank[x] - (ll)4e18 : rd[x];
            cand.push_back({key, x});
        }
        sort(cand.begin(), cand.end());
        int chosen = -1;
        for (auto& c : cand) {
            int x = c.second;
            if (prune && L + rd[x] > Bud) continue;
            if (hi[x] != minHi) {
                seq.push_back(x);
                bool ok = edfComplete(seq, nullptr, 0);
                seq.pop_back();
                if (!ok) continue;
            }
            chosen = x; break;
        }
        if (chosen < 0) {
            vector<int> full;
            if (edfComplete(seq, &full, 1)) tryOrder(full, "closure-edf-tail");
            return false;
        }
        int x = chosen;
        L += rd[x];
        seq.push_back(x); placed[x] = 1;
        for (int y = 0; y < N; ++y) if (!placed[y]) rd[y] -= D[(size_t)y * N + x];
    }
    out = seq;
    return true;
}

// ---------------------------------------------------------------- solution state for local search
struct Sol {
    vector<int> p, pos; ll C = 0, G = 0, E = 0;
    void load(const vector<int>& q) {
        WKC(6, N);
        p = q; pos.assign(N, 0);
        for (int k = 0; k < N; ++k) pos[p[k]] = k;
        Eval e = evaluate(p); C = e.C; G = e.G; E = e.E;
    }
};
// edge delta of swapping adjacent segments [i..j],[j+1..k] -> [j+1..k],[i..j]
static inline void edgeDelta(const Sol& s, int i, int j, int k, ll& dG, ll& dE) {
    int p = i > 0 ? s.p[i - 1] : -1, q = k + 1 < N ? s.p[k + 1] : -1;
    int a0 = s.p[i], ae = s.p[j], b0 = s.p[j + 1], be = s.p[k];
    dG = (ll)S(p, b0) + S(be, a0) + S(ae, q) - S(p, a0) - S(ae, b0) - S(be, q);
    dE = (ll)R(p, b0) + R(be, a0) + R(ae, q) - R(p, a0) - R(ae, b0) - R(be, q);
}
static inline void applySwap(Sol& s, int i, int j, int k, ll dC, ll dG, ll dE) {
    WKC(6, 2 * (k - i + 1));
    rotate(s.p.begin() + i, s.p.begin() + j + 1, s.p.begin() + k + 1);
    for (int t = i; t <= k; ++t) s.pos[s.p[t]] = t;
    s.C += dC; s.G += dG; s.E += dE;
}
static inline double scoreDelta(ll H, ll dG, ll dC, ll dE) {
    double v = -(double)dC / (double)Bud - 0.002 * (double)dE / 1000.0;
    ll H2 = H + dG;
    if (H > 0 && H2 > 0) return log1p((double)dG / (double)H) + v;
    if (H == 0 && H2 > 0) return 1e18;
    if (H > 0 && H2 == 0) return -1e18;
    return v;
}

// Enumerate legal block moves of block [a, a+L-1]; callback(i,j,k,dC) for each legal segment swap.
// Stops a direction on irreversible illegality (precedence, window) or when maxDist reached.
template <class F>
static void sweepBlock(const Sol& s, int a, int L, int maxDist, int dir, F&& cb) {
    int e = a + L - 1;
    if (e >= N) return;
    WKC(7, 8 + 2 * L);
    ll OA = 0, WA = 0; BS dA, aA;
    int slackR = INT_MAX, slackL = INT_MAX;
    for (int t = a; t <= e; ++t) {
        int x = s.p[t]; OA += O[x]; WA += W[x];
        slackR = min(slackR, hi[x] - t); slackL = min(slackL, t - lo[x]);
    }
    if (dir >= 0) {
        for (int t = a; t <= e; ++t) dA |= des[s.p[t]];
        ll OB = 0, WB = 0;
        for (int k = e + 1, d = 1; k < N && d <= maxDist; ++k, ++d) {
            int b = s.p[k];
            if (dA[b] || k - L < lo[b] || d > slackR) break;
            WKC(8, 1);
            OB += O[b]; WB += W[b];
            if (!cb(a, e, k, OB * WA - OA * WB)) return;
        }
    }
    if (dir <= 0) {
        for (int t = a; t <= e; ++t) aA |= anc[s.p[t]];
        ll OB = 0, WB = 0;
        for (int t = a - 1, d = 1; t >= 0 && d <= maxDist; --t, ++d) {
            int b = s.p[t];
            if (aA[b] || t + L > hi[b] || d > slackL) break;
            WKC(8, 1);
            OB += O[b]; WB += W[b];
            if (!cb(t, a - 1, e, OA * WB - OB * WA)) return;
        }
    }
}

// Enumerate legal non-adjacent exchanges x=p[a] <-> y=p[b], b in (a, a+maxDist]; others keep slots.
// callback(a, b, dC). Stops when x would pass one of its descendants.
template <class F>
static void sweepSwap(const Sol& s, int a, int maxDist, F&& cb) {
    int x = s.p[a];
    if (a < lo[x]) return;
    BS seg; seg[x] = 1;          // agents in [a, b-1]
    ll OM = 0, WM = 0;
    WKC(7, 4);
    for (int b = a + 1, d = 1; b < N && d <= maxDist; ++b, ++d) {
        int y = s.p[b];
        WKC(8, 2);
        if (des[x][y]) break;     // x cannot move past y (or anything beyond)
        if (b <= hi[x] && lo[y] <= a && (anc[y] & seg).none()) {
            ll dC = O[y] * WM + OM * W[x] + O[y] * W[x] - O[x] * WM - OM * W[y] - O[x] * W[y];
            if (!cb(a, b, dC)) return;
        }
        if (b > hi[x]) break;
        seg[y] = 1; OM += O[y]; WM += W[y];
    }
}
static inline void swapEdgeDelta(const Sol& s, int a, int b, ll& dG, ll& dE) {
    int x = s.p[a], y = s.p[b];
    int pa = a > 0 ? s.p[a - 1] : -1, na = s.p[a + 1];
    int pb = s.p[b - 1], nb = b + 1 < N ? s.p[b + 1] : -1;
    if (b == a + 1) {
        dG = (ll)S(pa, y) + S(y, x) + S(x, nb) - S(pa, x) - S(x, y) - S(y, nb);
        dE = (ll)R(pa, y) + R(y, x) + R(x, nb) - R(pa, x) - R(x, y) - R(y, nb);
    } else {
        dG = (ll)S(pa, y) + S(y, na) + S(pb, x) + S(x, nb) - S(pa, x) - S(x, na) - S(pb, y) - S(y, nb);
        dE = (ll)R(pa, y) + R(y, na) + R(pb, x) + R(x, nb) - R(pa, x) - R(x, na) - R(pb, y) - R(y, nb);
    }
}
static inline void applyExchange(Sol& s, int a, int b, ll dC, ll dG, ll dE) {
    swap(s.p[a], s.p[b]); s.pos[s.p[a]] = a; s.pos[s.p[b]] = b;
    s.C += dC; s.G += dG; s.E += dE;
}

// Cost-only best-improvement descent over block moves (len 1..4). Returns true if improved.
static bool costDescent(Sol& s, double deadline) {
    bool any = false, improved = true;
    while (improved && elapsed() < deadline) {
        improved = false;
        for (int a = 0; a < N; ++a) {
            for (int L = 1; L <= 4 && a + L <= N; ++L) {
                ll bestD = 0; int bi = -1, bj = -1, bk = -1;
                sweepBlock(s, a, L, N, 0, [&](int i, int j, int k, ll dC) {
                    if (dC < bestD) { bestD = dC; bi = i; bj = j; bk = k; }
                    return true;
                });
                if (bi >= 0) {
                    ll dG, dE; edgeDelta(s, bi, bj, bk, dG, dE);
                    applySwap(s, bi, bj, bk, bestD, dG, dE);
                    improved = any = true;
                }
            }
            ll bestD = 0; int bb = -1;
            sweepSwap(s, a, N, [&](int, int b, ll dC) { if (dC < bestD) { bestD = dC; bb = b; } return true; });
            if (bb >= 0) {
                ll dG, dE; swapEdgeDelta(s, a, bb, dG, dE);
                applyExchange(s, a, bb, bestD, dG, dE);
                improved = any = true;
            }
        }
    }
    return any;
}

// Exact minimum-cost reordering of window [st, st+b) with the exterior fixed.
static bool windowDP(Sol& s, int st, int b) {
    if (st + b > N) b = N - st;
    if (b < 2) return false;
    vector<int> A(s.p.begin() + st, s.p.begin() + st + b);
    vector<int> pm(b, 0);
    for (int x = 0; x < b; ++x) for (int y = 0; y < b; ++y) if (anc[A[x]][A[y]]) pm[x] |= 1 << y;
    int F = 1 << b;
    WKC(9, (ull)F * (b + 2) + b * b);
    vector<ll> Dp(F, LLONG_MAX), osum(F, 0);
    vector<signed char> par(F, -1);
    for (int m = 1; m < F; ++m) { int lb = __builtin_ctz(m); osum[m] = osum[m & (m - 1)] + O[A[lb]]; }
    Dp[0] = 0;
    for (int m = 0; m < F; ++m) {
        if (Dp[m] == LLONG_MAX) continue;
        WKC(18, b);
        int slot = st + __builtin_popcount(m);
        for (int x = 0; x < b; ++x) {
            if (m >> x & 1) continue;
            if ((pm[x] & m) != pm[x]) continue;
            int ag = A[x];
            if (slot < lo[ag] || slot > hi[ag]) continue;
            ll v = Dp[m] + osum[m] * W[ag];
            int nm = m | 1 << x;
            if (v < Dp[nm]) { Dp[nm] = v; par[nm] = (signed char)x; }
        }
    }
    ll cur = 0, oacc = 0;
    for (int x = 0; x < b; ++x) { cur += oacc * W[A[x]]; oacc += O[A[x]]; }
    if (Dp[F - 1] >= cur) return false;
    vector<int> nw(b);
    int m = F - 1;
    for (int t = b - 1; t >= 0; --t) { int x = par[m]; nw[t] = A[x]; m ^= 1 << x; }
    vector<int> save = s.p; ll oldC = s.C;
    for (int t = 0; t < b; ++t) s.p[st + t] = nw[t];
    s.load(s.p);
    if (!evaluate(s.p).structural || s.C - oldC != Dp[F - 1] - cur) { ++dpBad; s.load(save); return false; }
    return true;
}

// Exact min-cost reassignment of the agents occupying an arbitrary sorted slot set,
// all other agents fixed. Interaction with fixed agents depends only on the slot.
static bool slotDP(Sol& s, vector<int> slots) {
    sort(slots.begin(), slots.end());
    slots.erase(unique(slots.begin(), slots.end()), slots.end());
    int b = slots.size();
    if (b < 2 || b > 16) return false;
    vector<int> A(b);
    vector<char> sel(N, 0);
    for (int t = 0; t < b; ++t) { A[t] = s.p[slots[t]]; sel[slots[t]] = 1; }
    // fixed sums: O before slot, W after slot
    vector<ll> ob(b), wa(b);
    {
        ll acc = 0; int t = 0;
        for (int q = 0; q < N && t < b; ++q) { if (q == slots[t]) { ob[t++] = acc; } else acc += O[s.p[q]]; }
        acc = 0; t = b - 1;
        for (int q = N - 1; q >= 0 && t >= 0; --q) { if (q == slots[t]) { wa[t--] = acc; } else acc += W[s.p[q]]; }
    }
    // legality bounds from fixed relatives
    vector<int> mxA(b, -1), mnD(b, N);
    vector<int> pm(b, 0);
    for (int x = 0; x < b; ++x) {
        int ax = A[x];
        for (int y = 0; y < b; ++y) if (anc[ax][A[y]]) pm[x] |= 1 << y;
        for (int u : predl[ax]) if (!sel[s.pos[u]]) mxA[x] = max(mxA[x], s.pos[u]);
        for (int v : succ[ax]) if (!sel[s.pos[v]]) mnD[x] = min(mnD[x], s.pos[v]);
    }
    int F = 1 << b;
    WKC(9, (ull)F * (b + 2) + 3 * N + b * b);
    vector<ll> Dp(F, LLONG_MAX), osum(F, 0);
    vector<signed char> par(F, -1);
    for (int m = 1; m < F; ++m) { int lb = __builtin_ctz(m); osum[m] = osum[m & (m - 1)] + O[A[lb]]; }
    Dp[0] = 0;
    for (int m = 0; m < F; ++m) {
        if (Dp[m] == LLONG_MAX) continue;
        WKC(18, b);
        int t = __builtin_popcount(m);
        if (t >= b) continue;  // full mask: no successor (slots[b] is out of range)
        int slot = slots[t];
        for (int x = 0; x < b; ++x) {
            if (m >> x & 1) continue;
            if ((pm[x] & m) != pm[x]) continue;
            int ag = A[x];
            if (slot < lo[ag] || slot > hi[ag] || slot <= mxA[x] || slot >= mnD[x]) continue;
            ll v = Dp[m] + osum[m] * W[ag] + W[ag] * ob[t] + O[ag] * wa[t];
            int nm = m | 1 << x;
            if (v < Dp[nm]) { Dp[nm] = v; par[nm] = (signed char)x; }
        }
    }
    ll cur = 0, oacc = 0;
    for (int t = 0; t < b; ++t) { int ag = A[t]; cur += oacc * W[ag] + W[ag] * ob[t] + O[ag] * wa[t]; oacc += O[ag]; }
    if (Dp[F - 1] >= cur) return false;
    vector<int> nw(b);
    int m = F - 1;
    for (int t = b - 1; t >= 0; --t) { int x = par[m]; nw[t] = A[x]; m ^= 1 << x; }
    vector<int> save = s.p; ll oldC = s.C;
    for (int t = 0; t < b; ++t) s.p[slots[t]] = nw[t];
    s.load(s.p);
    if (!evaluate(s.p).structural || s.C - oldC != Dp[F - 1] - cur) { ++dpBad; s.load(save); return false; }
    return true;
}
// Sample slot sets: flexible slots near one or two random centres.
static bool randomSlotDP(Sol& s, int K) {
    vector<int> slots;
    WKC(10, 4 * K * K);
    int c1 = (int)(rng() % N), c2 = (int)(rng() % N);
    bool two = rng() & 1;
    auto collect = [&](int c, int want) {
        for (int d = 0; d < N && want > 0; ++d) {
            for (int sg = -1; sg <= 1; sg += 2) {
                int t = c + sg * d;
                if (d == 0 && sg == 1) continue;
                if (t < 0 || t >= N || want <= 0) continue;
                int ag = s.p[t];
                if (hi[ag] == lo[ag]) continue;
                if (find(slots.begin(), slots.end(), t) != slots.end()) continue;
                slots.push_back(t); --want;
            }
        }
    };
    if (two) { collect(c1, K / 2); collect(c2, K - K / 2); } else collect(c1, K);
    return slotDP(s, slots);
}

// Balas-Simonetti neighbourhood (exact large-neighbourhood repair). With the current order r as
// reference, find the cheapest order pi such that r[i] precedes r[j] whenever j - i >= k. After p
// placements every r[i] with i <= p-k is placed and none with i >= p+k, so the DP state is the
// set of placed agents inside the window r[p-k+1 .. p+k-1] (2k-1 bits, k-1 of them set); the
// placed set, hence the prefix output sum and the cost of the next agent W_x * (L0 + prefix O),
// is a function of (p, mask). Precedence (window-internal preds via an offset mask; earlier preds
// are placed by construction) and position windows are checked per transition. O(N C(2k-1,k-1) k).
static long long g_bsnCalls = 0, g_bsnWins = 0;
static bool bsnDP(Sol& s, int k) {
    if (N < 4) return false;
    k = max(2, min(k, min(9, N / 2)));
    const int Wd = 2 * k - 1;
    ++g_bsnCalls;
    static vector<int> pmask, where;
    static vector<vector<pair<int, signed char>>> par;
    struct St { unsigned m; ll c, po; };
    static vector<St> cur, nxt;
    pmask.assign(N, 0);
    for (int j = 0; j < N; ++j) for (int u : predl[s.p[j]]) { int d = j - s.pos[u]; if (d > 0 && d < Wd) pmask[j] |= 1 << d; }
    where.assign(1u << Wd, -1);
    if ((int)par.size() < N + 1) par.resize(N + 1);
    cur.clear(); cur.push_back({(1u << (k - 1)) - 1, 0, 0});
    par[0].assign(1, {-1, -1});
    static vector<unsigned> touched;
    ull work = 0;
    for (int p = 0; p < N; ++p) {
        int b = p - k + 1;
        nxt.clear(); par[p + 1].clear(); touched.clear();
        for (int si = 0; si < (int)cur.size(); ++si) {
            const St st = cur[si];
            for (int t = 0; t < Wd; ++t) {
                if (st.m >> t & 1) continue;
                int j = b + t;
                if (j < 0) continue;
                if (j >= N) break;
                if (t >= k) { unsigned need = (1u << (t - k + 1)) - 1; if ((st.m & need) != need) break; }
                ++work;
                int x = s.p[j];
                if (p < lo[x] || p > hi[x]) continue;
                bool ok = true;
                for (int d = pmask[j]; d; d &= d - 1) { int dd = __builtin_ctz(d); if (t - dd >= 0 && !(st.m >> (t - dd) & 1)) { ok = false; break; } }
                if (!ok) continue;
                unsigned m2 = st.m | (1u << t);
                if (!(m2 & 1)) continue;
                m2 >>= 1;
                ll c2 = st.c + W[x] * (L0 + st.po);
                int& w = where[m2];
                if (w < 0) { w = (int)nxt.size(); nxt.push_back({m2, c2, st.po + O[x]}); par[p + 1].push_back({si, (signed char)t}); touched.push_back(m2); }
                else if (c2 < nxt[w].c) { nxt[w].c = c2; par[p + 1][w] = {si, (signed char)t}; }
            }
        }
        for (unsigned m : touched) where[m] = -1;
        swap(cur, nxt);
        if (cur.empty()) { WKC(WK_DP_STATES, work); return false; }
    }
    WKC(WK_DP_STATES, work);
    WKC(WK_DP_LIVE, work / 4);
    unsigned fin = (1u << (k - 1)) - 1;
    int fi = -1;
    for (int i = 0; i < (int)cur.size(); ++i) if (cur[i].m == fin) fi = i;
    if (fi < 0) return false;
    ll curC = 0, acc = L0;
    for (int q = 0; q < N; ++q) { curC += W[s.p[q]] * acc; acc += O[s.p[q]]; }
    if (cur[fi].c >= curC) return false;
    vector<int> nw(N);
    int si = fi;
    for (int p = N; p >= 1; --p) {
        auto pr = par[p][si];
        nw[p - 1] = s.p[(p - 1 - k + 1) + pr.second];
        si = pr.first;
    }
    vector<int> save = s.p; ll oldC = s.C;
    s.load(nw);
    if (!evaluate(s.p).structural || s.C - oldC != cur[fi].c - curC) { ++dpBad; s.load(save); return false; }
    ++g_bsnWins;
    return true;
}
static int g_vns = 0;
static int g_bsnK = 0;   // FB_BSN=k: run the Balas-Simonetti DP inside costRepair

// Targeted slot sets for the exact slot DP (Experiment B).
//   kind 1 (inversion): sample positions, find the partner y after x with the largest
//          precedence-free weighted inversion O_x W_y - O_y W_x, take slots around both;
//   kind 2 (chain): an agent and its ancestors placed shortly before it, plus the slots just
//          in front of the earliest of them (so the chain can move forward as a unit);
//   kind 3 (hub): a high-O agent with descendants and the slots after it (readers it delays).
// Every set goes through the unchanged slotDP, which accounts for all exterior interactions.
static int g_slotMode = 0, g_slotK = 13;
static long long g_slotCalls[4], g_slotWins[4];
static bool targetedSlotDP(Sol& s, int K, int kind) {
    if (kind == 0) return randomSlotDP(s, K);
    vector<int> slots; slots.reserve(K);
    static vector<char> in; in.assign(N, 0);
    WKC(10, 4 * K * K);
    auto take = [&](int t) { if (t >= 0 && t < N && !in[t] && hi[s.p[t]] != lo[s.p[t]] && (int)slots.size() < K) { in[t] = 1; slots.push_back(t); } };
    auto near = [&](int c, int want) {
        int goal = min(K, (int)slots.size() + want);
        for (int d = 0; d < N && (int)slots.size() < goal; ++d) { take(c - d); if (d) take(c + d); }
    };
    const int D = 48;
    if (kind == 1) {
        ll best = 0; int bi = -1, bj = -1;
        for (int smp = 0; smp < 6; ++smp) {
            int i = (int)(rng() % N), x = s.p[i];
            for (int j = i + 1; j < N && j <= i + D; ++j) {
                int y = s.p[j];
                WKC(WK_SWEEP_STEP, 1);
                if (des[x][y]) continue;
                ll v = O[x] * W[y] - O[y] * W[x];
                if (v > best) { best = v; bi = i; bj = j; }
            }
        }
        if (bi < 0) return randomSlotDP(s, K);
        near(bi, K / 2); near(bj, K - (int)slots.size());
    } else if (kind == 2) {
        int c = (int)(rng() % N), x = s.p[c];
        int first = c;
        take(c);
        for (int t = c - 1; t >= 0 && t >= c - D && (int)slots.size() < (K + 1) / 2; --t)
            if (anc[x][s.p[t]]) { take(t); first = t; }
        for (int t = first - 1; t >= 0 && (int)slots.size() < K; --t) take(t);
        near(c, K - (int)slots.size());
    } else {
        int c = -1; ll bo = -1;
        for (int smp = 0; smp < 6; ++smp) { int t = (int)(rng() % N); int x = s.p[t]; if (des[x].any() && O[x] > bo) { bo = O[x]; c = t; } }
        if (c < 0) return randomSlotDP(s, K);
        take(c);
        for (int t = c + 1; t < N && (int)slots.size() < K; ++t) take(t);
        near(c, K - (int)slots.size());
    }
    return slotDP(s, slots);
}

// Window rebuild (compound move): reorder the agents in slots [t, t+K) by Sidney closure greedy
// restricted to them (minimum-ratio closed subset of the remaining window agents first, Smith
// order inside), with releases lo, deadlines min(hi, t+K-1), a saturated-deadline filter and an
// EDF completion oracle on the window. Exterior agents keep their slots, so every interaction
// with them is unchanged and only the window-internal cost sum_{i<j} O_i W_j can differ.
// Applies the new order when it is cheaper (or always when force); returns true if applied.
static long long g_wrCalls = 0, g_wrWins = 0, g_wrFail = 0;
static bool windowRebuild(Sol& s, int t, int K, double noise, bool force) {
    if (t < 0) t = 0;
    if (t + K > N) K = N - t;
    if (K < 3) return false;
    ++g_wrCalls;
    int e = t + K - 1;
    BS pool, done;
    for (int q = t; q <= e; ++q) pool[s.p[q]] = 1;
    static vector<int> A, dl, seq, cnt;
    A.assign(s.p.begin() + t, s.p.begin() + e + 1);
    vector<ll> oN;
    const vector<ll>* op = nullptr;
    if (noise > 0) {
        uniform_real_distribution<double> U(1.0 - noise, 1.0 + noise);
        oN = O; for (int x : A) oN[x] = (ll)llround(O[x] * U(rng));
        op = &oN;
    }
    const vector<ll>& OO = op ? *op : O;
    dl.assign(N, 0);
    for (int x : A) dl[x] = min(hi[x], e);
    seq.clear();
    BS target;
    WKC(WK_CLOSURE, 4 * K);
    // EDF oracle on the window: can `rem` fill slots k0..e?
    auto edfOK = [&](const BS& rem, int k0) -> bool {
        BS left = rem;
        WKC(WK_FB_EDF, (ull)K * 2);
        for (int k = k0; k <= e; ++k) {
            int bx = -1;
            for (int x = left._Find_first(); x < N; x = left._Find_next(x)) {
                if (lo[x] > k || (anc[x] & left).any()) continue;
                if (bx < 0 || dl[x] < dl[bx] || (dl[x] == dl[bx] && smithRank[x] < smithRank[bx])) bx = x;
            }
            if (bx < 0 || dl[bx] < k) return false;
            left[bx] = 0;
        }
        return true;
    };
    for (int k = t; k <= e; ++k) {
        BS rem = pool & ~done;
        // saturated deadline among remaining window agents
        cnt.assign(K, 0);
        for (int x = rem._Find_first(); x < N; x = rem._Find_next(x)) { if (dl[x] < k) { ++g_wrFail; return false; } cnt[dl[x] - t]++; }
        int cum = 0, dstar = e;
        for (int d = k; d <= e; ++d) { cum += cnt[d - t]; if (d - k + 1 - cum == 0) { dstar = d; break; } }
        if ((target & rem).none()) {
            ll bo = -1, bw = 1; BS bestA;
            for (int x = rem._Find_first(); x < N; x = rem._Find_next(x)) {
                if ((anc[x] & rem).any()) continue;
                if (bo < 0 || (__int128)OO[x] * bw < (__int128)bo * W[x]) { bo = OO[x]; bw = W[x]; bestA.reset(); bestA[x] = 1; }
            }
            sidneyRefine(rem, bo, bw, bestA, op);
            target = bestA;
        }
        // candidates: ready, released, within the saturated deadline; target first in Smith order
        int chosen = -1;
        static vector<pair<ll,int>> cand;
        cand.clear();
        for (int x = rem._Find_first(); x < N; x = rem._Find_next(x)) {
            if (lo[x] > k || dl[x] > dstar || (anc[x] & rem).any()) continue;
            cand.push_back({target[x] ? (ll)smithRank[x] - (ll)4e18 : (ll)smithRank[x], x});
        }
        sort(cand.begin(), cand.end());
        for (auto& c : cand) {
            int x = c.second;
            BS r2 = rem; r2[x] = 0;
            if (k < e && !edfOK(r2, k + 1)) continue;
            chosen = x; break;
        }
        if (chosen < 0) { ++g_wrFail; return false; }
        seq.push_back(chosen); done[chosen] = 1;
    }
    ll oldC = 0, newC = 0, acc = 0;
    for (int q = 0; q < K; ++q) { oldC += acc * W[A[q]]; acc += O[A[q]]; }
    acc = 0;
    for (int q = 0; q < K; ++q) { newC += acc * W[seq[q]]; acc += O[seq[q]]; }
    if (!force && newC >= oldC) return false;
    if (newC == oldC && equal(seq.begin(), seq.end(), A.begin())) return false;
    vector<int> save = s.p; ll c0 = s.C;
    for (int q = 0; q < K; ++q) s.p[t + q] = seq[q];
    s.load(s.p);
    if (!evaluate(s.p).structural || s.C - c0 != newC - oldC) { ++dpBad; s.load(save); return false; }
    if (newC < oldC) ++g_wrWins;
    return true;
}
static int g_wrMode = 0, g_wrK = 64;   // FB_WR: 1 = rebuild sweep inside costRepair

static void costRepair(Sol& s, double deadline) {
    for (int round = 0; round < 50 && elapsed() < deadline; ++round) {
        bool imp = costDescent(s, deadline);
        int b = N <= 12 ? N : 12;
        for (int st = 0; st + 1 < N && elapsed() < deadline; st += max(1, b / 2))
            if (windowDP(s, st, b)) imp = true;
        if (g_bsnK > 0 && s.C > Bud && elapsed() < deadline && bsnDP(s, g_bsnK)) { imp = true; costDescent(s, deadline); }
        if ((g_wrMode & 1) && s.C > Bud && N > 12) {
            int K = min(N, g_wrK);
            for (int st = 0; st < N && elapsed() < deadline; st += max(1, K / 2))
                if (windowRebuild(s, st, K, 0, false)) { imp = true; costDescent(s, deadline); }
        }
        if (s.C > Bud) {
            // Cap the failure streak: at N = 500, 2N consecutive failing 13-slot DPs made each
            // repair cost 0.1-0.4 s and starved the cost ILS (reviews/FINAL_REVIEW.md 3.1).
            int K = min(N, g_slotK), fails = 0, maxFails = min(2 * N, 64);
            for (int t = 0; t < 4 * N && fails < maxFails && s.C > Bud && elapsed() < deadline; ++t) {
                int kind = g_slotMode < 4 ? g_slotMode : (int)(rng() % 4);
                ++g_slotCalls[kind];
                if (targetedSlotDP(s, K, kind)) { imp = true; fails = 0; ++g_slotWins[kind]; } else ++fails;
            }
        }
        tryOrder(s.p, "repair");
        if (s.C <= Bud || !imp) break;
    }
}

// Random legal kick (ignores cost) used by the cost ILS.
static bool randomMove(Sol& s, int maxDist) {
    int L = 1 + (int)(rng() % 3);
    if (L > N) L = N;
    int a = (int)(rng() % (N - L + 1));
    int dir = (rng() & 1) ? 1 : -1;
    int target = 1 + (int)(rng() % maxDist);
    int fi = -1, fj = -1, fk = -1; ll fc = 0; int cnt = 0;
    sweepBlock(s, a, L, target, dir, [&](int i, int j, int k, ll dC) { fi = i; fj = j; fk = k; fc = dC; ++cnt; return true; });
    if (fi < 0) return false;
    ll dG, dE; edgeDelta(s, fi, fj, fk, dG, dE);
    applySwap(s, fi, fj, fk, fc, dG, dE);
    return true;
}

// ---------------------------------------------------------------- elite pool ILS (Experiments C/D)
// A small pool of structurally valid, cost-repaired orders kept pairwise apart by mean position
// displacement. Each round picks a parent (the cheapest half the time, else a random elite) and
// an operator, repairs the child with costRepair and offers it to the pool:
//   0 kick:     2..10 random legal block moves (the baseline ILS kick)
//   1 rebuild:  force a noisy Sidney rebuild of a random window (16..96 slots), a structured kick
//   2 relink:   path relinking from the parent toward another elite by legal insertions; the
//               cheapest intermediate in the middle 20..80 % of the path is repaired
//   3 restart:  noisy exact-Sidney closure construction from scratch
// With FB_ILS=2 the operator is drawn with probability proportional to (reward + 1) / (seconds
// + 0.05), floor 5 %: reward 1 for a new cheapest order, 0.25 for a new elite.
struct Elite { vector<int> p; ll C; ull h; };
static vector<Elite> elites;
static int g_ilsMode = 0, g_eliteMax = 8;
static double g_eliteDist = 0.5;
static long long g_opCnt[4], g_opNew[4], g_opElite[4]; static double g_opTime[4], g_opRew[4];
static ull orderHash(const vector<int>& p) { ull h = 1469598103934665603ULL; for (int x : p) h = (h ^ (ull)x) * 1099511628211ULL; return h; }
static double posDist(const vector<int>& a, const vector<int>& b) {
    static vector<int> pa; pa.assign(N, 0);
    for (int k = 0; k < N; ++k) pa[a[k]] = k;
    ll d = 0; for (int k = 0; k < N; ++k) d += abs(pa[b[k]] - k);
    WKC(WK_LOAD, 2 * N);
    return (double)d / N;
}
static bool offerElite(const Sol& c) {  // true if c entered the pool
    ull h = orderHash(c.p);
    for (auto& e : elites) if (e.h == h) return false;
    int nearI = -1; double nearD = 1e18;
    for (int i = 0; i < (int)elites.size(); ++i) { double d = posDist(elites[i].p, c.p); if (d < nearD) { nearD = d; nearI = i; } }
    if (nearI >= 0 && nearD < g_eliteDist) {
        if (c.C < elites[nearI].C) { elites[nearI] = {c.p, c.C, h}; return true; }
        return false;
    }
    if ((int)elites.size() < g_eliteMax) { elites.push_back({c.p, c.C, h}); return true; }
    int w = 0; for (int i = 1; i < (int)elites.size(); ++i) if (elites[i].C > elites[w].C) w = i;
    if (c.C < elites[w].C) { elites[w] = {c.p, c.C, h}; return true; }
    return false;
}
// Move the agent at position q to position k (k < q: others in [k, q-1] shift right; k > q:
// others in [q+1, k] shift left) if legal; returns cost delta through `dC`.
static bool insertLegal(const Sol& s, int q, int k, ll& dC) {
    int x = s.p[q];
    if (k < lo[x] || k > hi[x]) return false;
    ll d = 0;
    WKC(WK_SWEEP_STEP, abs(q - k) + 1);
    if (k < q) {
        for (int t = k; t < q; ++t) { int m = s.p[t]; if (anc[x][m] || t + 1 > hi[m]) return false; d += O[x] * W[m] - O[m] * W[x]; }
    } else {
        for (int t = q + 1; t <= k; ++t) { int m = s.p[t]; if (des[x][m] || t - 1 < lo[m]) return false; d += O[m] * W[x] - O[x] * W[m]; }
    }
    dC = d; return true;
}
static bool relink(Sol& s, const vector<int>& guide) {
    vector<int> pos = s.pos;
    vector<int> cur = s.p;
    ll C = s.C, bestC = LLONG_MAX; vector<int> bestP;
    int steps = 0, total = 0;
    for (int k = 0; k < N; ++k) if (cur[k] != guide[k]) ++total;
    if (total < 4) return false;
    Sol w; w.p = cur; w.pos = pos; w.C = C;
    for (int k = 0; k < N; ++k) {
        int x = guide[k];
        if (w.p[k] == x) continue;
        int q = w.pos[x];
        ll dC;
        if (!insertLegal(w, q, k, dC)) continue;
        WKC(WK_LOAD, abs(q - k) + 1);
        if (q > k) rotate(w.p.begin() + k, w.p.begin() + q, w.p.begin() + q + 1);
        else rotate(w.p.begin() + q, w.p.begin() + q + 1, w.p.begin() + k + 1);
        for (int t = min(q, k); t <= max(q, k); ++t) w.pos[w.p[t]] = t;
        w.C += dC; ++steps;
        if (steps >= total / 5 && steps <= total * 4 / 5 && w.C < bestC) { bestC = w.C; bestP = w.p; }
    }
    if (bestP.empty()) return false;
    s.load(bestP);
    return true;
}
static void eliteIls(double cutoff) {
    if (!cheapest.has) return;
    { Sol c; c.load(cheapest.p); offerElite(c); }
    double opW[4] = {1, 1, 1, 1};
    long long round = 0;
    while (!best.has && elapsed() < cutoff) {
        ++round;
        int op;
        if (g_ilsMode == 2) {
            double sc[4], tot = 0;
            for (int i = 0; i < 4; ++i) { sc[i] = (g_opRew[i] + 1.0) / (g_opTime[i] + 0.05); tot += sc[i]; }
            for (int i = 0; i < 4; ++i) sc[i] = max(0.05, sc[i] / tot);
            double r = (double)(rng() % 1000000) / 1e6 * (sc[0] + sc[1] + sc[2] + sc[3]);
            op = 0; while (op < 3 && r >= sc[op]) { r -= sc[op]; ++op; }
        } else {
            double tot = opW[0] + opW[1] + opW[2] + opW[3];
            double r = (double)(rng() % 1000000) / 1e6 * tot;
            op = 0; while (op < 3 && r >= opW[op]) { r -= opW[op]; ++op; }
        }
        if (op == 2 && elites.size() < 2) op = 0;
        double t0 = elapsed();
        const vector<int>& par = (rng() & 1) ? cheapest.p : elites[rng() % elites.size()].p;
        Sol t; t.load(par);
        ll parentC = t.C;
        bool ok = true;
        if (op == 0) {
            int kicks = 2 + (int)(rng() % (3 + round % 6));
            for (int q = 0; q < kicks; ++q) randomMove(t, 1 + (int)(rng() % max(1, N / 4)));
        } else if (op == 1) {
            int K = 16 + (int)(rng() % 81); K = min(K, N);
            int st = (int)(rng() % (N - K + 1));
            ok = windowRebuild(t, st, K, 0.5, true);
        } else if (op == 2) {
            int j = (int)(rng() % elites.size());
            if (elites[j].h == orderHash(t.p)) j = (j + 1) % elites.size();
            ok = relink(t, elites[j].p);
        } else {
            vector<int> cg;
            ok = closureGreedy(false, cg, 0.2, cutoff, 2);
            if (ok) t.load(cg);
        }
        (void)parentC;
        ll before = cheapest.C;
        if (ok) costRepair(t, cutoff);
        double rew = 0;
        if (ok && t.C < before) { rew = 1; ++g_opNew[op]; }
        if (ok && offerElite(t)) { rew += 0.25; ++g_opElite[op]; }
        ++g_opCnt[op]; g_opTime[op] += elapsed() - t0; g_opRew[op] += rew;
    }
}

// ---------------------------------------------------------------- score improvement (SA)
static void selfTest() {
    if (N > 8) { fprintf(stderr, "SELFTEST skipped N=%d\n", N); return; }
    // exhaustive structural feasibility on ORIGINAL constraints, and min-cost completion per prefix
    long long prefixes = 0, boundViol = 0, leafMismatch = 0, filterViol = 0, oracleMismatch = 0;
    double ratioSum = 0; long long ratioCnt = 0;
    vector<int> seq; vector<char> used(N, 0);
    function<ll(void)> minCompletion = [&]() -> ll {  // returns LLONG_MAX if not completable
        int k = seq.size();
        if (k == N) { Eval e = evaluate(seq); return e.structural ? e.C : LLONG_MAX; }
        ll bestc = LLONG_MAX;
        for (int x = 0; x < N; ++x) {
            if (used[x] || k < lo0[x] || k > hi0[x]) continue;
            bool ok = true; for (int u : predl[x]) if (!used[u]) ok = false;
            if (!ok) continue;
            used[x] = 1; seq.push_back(x);
            bestc = min(bestc, minCompletion());
            seq.pop_back(); used[x] = 0;
        }
        return bestc;
    };
    ll anyFeasible = minCompletion();
    bool edfOk = edfComplete({}, nullptr, 0);
    if (edfOk != (anyFeasible != LLONG_MAX)) oracleMismatch++;
    // enumerate prefixes with bound
    vector<ll> rd = rowDiff0; ll L = rootL;
    BS placed;
    vector<int> cnt;
    function<void(void)> rec = [&]() {
        int k = seq.size();
        ll mc = minCompletion();
        bool completable = mc != LLONG_MAX;
        bool edfC = edfComplete(seq, nullptr, 0);
        if (completable != edfC) oracleMismatch++;
        if (!completable) return;
        ++prefixes;
        if (L > mc) ++boundViol;
        if (mc > C0) { ratioSum += (double)(L - C0) / (double)(mc - C0); ++ratioCnt; }
        if (k == N) { Eval e = evaluate(seq); if (e.C != L) ++leafMismatch; return; }
        int dstar = slackFilter(placed, k, cnt);
        for (int x = 0; x < N; ++x) {
            if (used[x] || k < lo0[x] || k > hi0[x]) continue;
            bool ok = true; for (int u : predl[x]) if (!used[u]) ok = false;
            if (!ok) continue;
            used[x] = 1; seq.push_back(x);
            ll sub = minCompletion();
            bool filtered = dstar < 0 || hi[x] > dstar || lo[x] > k;
            if (filtered && sub != LLONG_MAX) ++filterViol;
            vector<ll> save = rd; ll Ls = L;
            L += rd[x]; placed[x] = 1;
            for (int y = 0; y < N; ++y) if (!placed[y]) rd[y] -= D[(size_t)y * N + x];
            rec();
            rd = save; L = Ls; placed[x] = 0;
            seq.pop_back(); used[x] = 0;
        }
    };
    rec();
    fprintf(stderr, "SELFTEST N=%d feasible=%d edf_mismatch=%lld prefixes=%lld bound_viol=%lld leaf_mismatch=%lld filter_viol=%lld mean_bound_ratio=%.4f\n",
            N, anyFeasible != LLONG_MAX, oracleMismatch, prefixes, boundViol, leafMismatch, filterViol,
            ratioCnt ? ratioSum / ratioCnt : 1.0);
}

// Randomised move check: every predicted delta/legality vs full re-evaluation.
static void moveTest(int iters) {
    if (!cheapest.has) return;
    Sol s; s.load(cheapest.p);
    long long checked = 0, bad = 0, dpChecked = 0;
    for (int it = 0; it < iters; ++it) {
        int kind = rng() % 3;
        if (kind == 0) {
            int L = 1 + rng() % 4, a = rng() % N, dir = (rng() & 1) ? 1 : -1, md = 1 + rng() % N;
            vector<array<ll,4>> mv;
            sweepBlock(s, a, L, md, dir, [&](int i, int j, int k, ll dC) { mv.push_back({i, j, k, dC}); return true; });
            for (auto& m : mv) {
                ll dG, dE; edgeDelta(s, m[0], m[1], m[2], dG, dE);
                Sol t = s; applySwap(t, m[0], m[1], m[2], m[3], dG, dE);
                Eval e = evaluate(t.p); ++checked;
                if (!e.structural || e.C != t.C || e.G != t.G || e.E != t.E) ++bad;
            }
            if (!mv.empty()) { auto& m = mv[rng() % mv.size()]; ll dG, dE; edgeDelta(s, m[0], m[1], m[2], dG, dE); applySwap(s, m[0], m[1], m[2], m[3], dG, dE); }
        } else if (kind == 1) {
            int a = rng() % N;
            vector<array<ll,2>> mv;
            sweepSwap(s, a, N, [&](int, int b, ll dC) { mv.push_back({b, dC}); return true; });
            for (auto& m : mv) {
                ll dG, dE; swapEdgeDelta(s, a, m[0], dG, dE);
                Sol t = s; applyExchange(t, a, m[0], m[1], dG, dE);
                Eval e = evaluate(t.p); ++checked;
                if (!e.structural || e.C != t.C || e.G != t.G || e.E != t.E) ++bad;
            }
            if (!mv.empty()) { auto& m = mv[rng() % mv.size()]; ll dG, dE; swapEdgeDelta(s, a, m[0], dG, dE); applyExchange(s, a, m[0], m[1], dG, dE); }
        } else {
            Sol t = s; randomSlotDP(t, min(N, 2 + (int)(rng() % 12))); ++dpChecked;
            if (t.C > s.C) ++bad;
            s = t;
        }
        if (evaluate(s.p).C != s.C) ++bad;
    }
    fprintf(stderr, "MOVETEST n=%d moves_checked=%lld dp_calls=%lld bad=%lld dp_rejected=%lld\n", N, checked, dpChecked, bad, dpBad);
}

// Differential tests for the advanced-feasibility code (FB_NEWTEST=<iters>, stderr):
//  - sidneyRefine vs brute force over all closed subsets of random ancestor-closed residuals
//    (N <= 18): the Dinkelbach ratio must equal the brute-force minimum ratio;
//  - insertLegal deltas vs full re-evaluation, and legality of every applied insertion;
//  - windowRebuild / relink outputs re-verified by evaluate (structure and cost).
static void newTest(int iters) {
    long long sidChecked = 0, sidBad = 0, insChecked = 0, insBad = 0, wrChecked = 0, wrBad = 0, rlChecked = 0, rlBad = 0;
    if (N <= 18) {
        for (int it = 0; it < iters; ++it) {
            // random ancestor-closed placed set: a random prefix of a random topological order
            vector<int> ord; { vector<int> indeg(N, 0); for (auto& e : edges) indeg[e.second]++;
                vector<int> rd; for (int i = 0; i < N; ++i) if (!indeg[i]) rd.push_back(i);
                while (!rd.empty()) { int j = (int)(rng() % rd.size()); int u = rd[j]; rd.erase(rd.begin() + j); ord.push_back(u);
                    for (int v : succ[u]) if (--indeg[v] == 0) rd.push_back(v); } }
            int k = (int)(rng() % N);
            BS unpl; for (int i = k; i < N; ++i) unpl[ord[i]] = 1;
            // brute force
            vector<int> U; for (int v = unpl._Find_first(); v < N; v = unpl._Find_next(v)) U.push_back(v);
            int u = U.size(); ll bo = -1, bw = 1;
            for (int m = 1; m < (1 << u); ++m) {
                BS S; ll so = 0, sw = 0; for (int i = 0; i < u; ++i) if (m >> i & 1) { S[U[i]] = 1; so += O[U[i]]; sw += W[U[i]]; }
                bool closed = true; for (int i = 0; i < u && closed; ++i) if (m >> i & 1) if (((anc[U[i]] & unpl) & ~S).any()) closed = false;
                if (closed && (bo < 0 || (__int128)so * bw < (__int128)bo * sw)) { bo = so; bw = sw; }
            }
            // Dinkelbach from the best ready singleton
            ll do_ = -1, dw = 1; BS A;
            for (int v : U) if ((anc[v] & unpl).none() && (do_ < 0 || (__int128)O[v] * dw < (__int128)do_ * W[v])) { do_ = O[v]; dw = W[v]; A.reset(); A[v] = 1; }
            sidneyRefine(unpl, do_, dw, A, nullptr);
            ++sidChecked;
            ll ao = 0, aw = 0; bool closed = true;
            for (int v = A._Find_first(); v < N; v = A._Find_next(v)) { ao += O[v]; aw += W[v]; if (((anc[v] & unpl) & ~A).any() || !unpl[v]) closed = false; }
            if (!closed || ao != do_ || aw != dw || (__int128)do_ * bw != (__int128)bo * dw) ++sidBad;
        }
    }
    if (cheapest.has) {
        Sol s; s.load(cheapest.p);
        for (int it = 0; it < iters; ++it) {
            int q = (int)(rng() % N), k = (int)(rng() % N);
            if (q == k) continue;
            ll dC;
            if (insertLegal(s, q, k, dC)) {
                vector<int> p2 = s.p;
                if (q > k) rotate(p2.begin() + k, p2.begin() + q, p2.begin() + q + 1);
                else rotate(p2.begin() + q, p2.begin() + q + 1, p2.begin() + k + 1);
                Eval e = evaluate(p2); ++insChecked;
                if (!e.structural || e.C != s.C + dC) ++insBad;
                else if (rng() % 4 == 0) s.load(p2);
            }
            if (it % 8 == 0) {
                Sol t = s; int K = 3 + (int)(rng() % min(N, 60)); int st = (int)(rng() % N);
                ll c0 = t.C; bool forced = rng() & 1;
                bool ap = windowRebuild(t, st, K, forced ? 0.5 : 0, forced);
                Eval e = evaluate(t.p); ++wrChecked;
                if (!e.structural || e.C != t.C || (ap && !forced && t.C >= c0)) ++wrBad;
            }
            if (it % 16 == 0) {
                vector<int> g; Sol t = s;
                if (closureGreedy(false, g, 0.3, 1e18, 2) && relink(t, g)) {
                    Eval e = evaluate(t.p); ++rlChecked;
                    if (!e.structural || e.C != t.C) ++rlBad;
                }
            }
        }
    }
    fprintf(stderr, "NEWTEST n=%d sidney=%lld/%lld insert=%lld/%lld rebuild=%lld/%lld relink=%lld/%lld (checked/bad) dp_rejected=%lld\n",
            N, sidChecked, sidBad, insChecked, insBad, wrChecked, wrBad, rlChecked, rlBad, dpBad);
}

// ---------------------------------------------------------------- exact search for tiny N
static void exactSmall() {
    vector<int> seq; BS placed; vector<ll> rd = rowDiff0; ll L = rootL;
    function<void(void)> rec = [&]() {
        int k = seq.size();
        if (k == N) { tryOrder(seq, "exact"); return; }
        for (int x = 0; x < N; ++x) {
            if (placed[x] || k < lo[x] || k > hi[x] || (anc[x] & placed) != anc[x]) continue;
            if (L + rd[x] > Bud) continue;  // admissible bound prune
            vector<ll> save = rd; ll Ls = L;
            L += rd[x]; placed[x] = 1; seq.push_back(x);
            for (int y = 0; y < N; ++y) if (!placed[y]) rd[y] -= D[(size_t)y * N + x];
            rec();
            seq.pop_back(); placed[x] = 0; rd = save; L = Ls;
        }
    };
    rec();
}

// ---------------------------------------------------------------- main
// ---------------------------------------------------------------- fb entry
struct FbResult { bool exact = false, hasBest = false, hasCheap = false; vector<int> best, cheap; double tFirst = -1; string src; };
static FbResult run(chrono::steady_clock::time_point start, double cutoff) {
    FbResult res;
    T0 = start;
    if (const char* e = getenv("MERGED_SEED")) rng.seed(strtoull(e, nullptr, 10));
    if (const char* e = getenv("FB_TRACE")) g_trace = atoi(e);
    if (getenv("FB_STATS")) g_stats = 1;
    if (getenv("FB_COSTMIN")) g_costmin = g_stats = 1;
    if (const char* e = getenv("FB_CG")) g_cgMode = atoi(e);
    if (const char* e = getenv("FB_SLOT")) g_slotMode = atoi(e);
    if (const char* e = getenv("FB_WR")) g_wrMode = atoi(e);
    if (const char* e = getenv("FB_ILS")) g_ilsMode = atoi(e);
    if (const char* e = getenv("FB_BSN")) g_bsnK = atoi(e);
    if (const char* e = getenv("FB_VNS")) g_vns = atoi(e);
    if (const char* e = getenv("FB_ELITE")) g_eliteMax = max(1, atoi(e));
    if (const char* e = getenv("FB_EDIST")) g_eliteDist = atof(e);
    if (const char* e = getenv("FB_WRK")) g_wrK = max(4, atoi(e));
    if (const char* e = getenv("FB_SLOTK")) g_slotK = max(2, min(16, atoi(e)));
    const Instance& I = g_inst;
    N = I.N; L0 = I.L0; Bud = I.B; M = I.M;
    Qt = I.Q; O = I.O; W = I.W; PO = I.PO;
    for (int i = 0; i < N; ++i) Qsum += Qt[i];
    Sm = I.S; Rm = I.R; edges = I.edges;
    lo0 = I.lo; hi0 = I.hi;
    if (!buildStructure()) {
        if (getenv("SB_LOG") || getenv("MERGED_LOG")) fprintf(stderr, "SB structure_infeasible\n");
        return res;
    }
    smithRank.assign(N, 0);
    {
        vector<int> ord(N); iota(ord.begin(), ord.end(), 0);
        sort(ord.begin(), ord.end(), smithLess);
        for (int r = 0; r < N; ++r) smithRank[ord[r]] = r;
        tryOrder(ord, "smith");
    }
    buildBound();
    if (getenv("SB_SELFTEST")) selfTest();
    auto finish = [&]() {
        if (best.has) { res.hasBest = true; res.best = best.p; }
        if (cheapest.has) { res.hasCheap = true; res.cheap = cheapest.p; }
        res.tFirst = firstFeasibleT; res.src = firstFeasibleSrc;
        return res;
    };
    if (N <= 9 && !getenv("SB_NOEXACT")) {  // exhaustive with admissible bound pruning: optimal points
        exactSmall();
        if (best.has) { res.exact = true; return finish(); }
    }
    if (const char* e = getenv("FB_FLOWCAL")) {  // work-clock calibration of the closure constructor
        int reps = atoi(e);
        ull c0[WK_NCAT]; memcpy(c0, g_cnt, sizeof c0);
        auto t0 = chrono::steady_clock::now();
        for (int r = 0; r < reps; ++r) { vector<int> o; closureGreedy(false, o, 0, 1e18, 2); }
        double sec = chrono::duration<double>(chrono::steady_clock::now() - t0).count();
        double other = 0;
        for (int c = 0; c < WK_NCAT; ++c) if (c != WK_FLOW) other += (double)(g_cnt[c] - c0[c]) * g_w[c] * 1e-12;
        fprintf(stderr, "FLOWCAL sec=%.4f other_pred=%.4f flow_units=%llu ps_per_flow_unit=%.1f\n", sec, other,
                g_cnt[WK_FLOW] - c0[WK_FLOW], (sec - other) * 1e12 / max(1.0, (double)(g_cnt[WK_FLOW] - c0[WK_FLOW])));
        exit(0);
    }
    if (getenv("FB_CGBENCH")) {  // construction-only comparison of the target modes (stderr)
        for (int m = 0; m <= 3; ++m) for (int pr = 1; pr >= 0; --pr) {
            vector<int> o; double t0 = elapsed(); long long f0 = g_flowCalls;
            bool ok = closureGreedy(pr, o, 0, 1e18, m);
            double t1 = elapsed();
            ll c = -1, c2 = -1;
            if (ok) { c = evaluate(o).C; Sol z; z.load(o); costRepair(z, t1 + 2.0); c2 = z.C; }
            fprintf(stderr, "CGBENCH mode=%d prune=%d ok=%d t=%.4f flows=%lld excess=%.5f repaired=%.5f trep=%.3f\n", m, pr, (int)ok, t1 - t0,
                    g_flowCalls - f0, ok ? 100.0 * (c - Bud) / Bud : 99.0, ok ? 100.0 * (c2 - Bud) / Bud : 99.0, elapsed() - t1);
        }
        exit(0);
    }
    vector<int> edf;
    if (edfComplete({}, &edf, 0)) tryOrder(edf, "edf");
    if (const char* e = getenv("SB_MOVETEST")) moveTest(atoi(e));
    if (const char* e = getenv("FB_NEWTEST")) { newTest(atoi(e)); exit(0); }
    vector<int> g;
    {
        vector<int> e2;
        if (edfComplete({}, &e2, 1)) tryOrder(e2, "edf-smith");
        if (greedyConstruct(0, true, g, 0)) tryOrder(g, "greedy");
        if (greedyConstruct(1, true, g, 0)) tryOrder(g, "greedy-score");
        if (!best.has && greedyConstruct(0, false, g, 0)) tryOrder(g, "greedy-noprune");
    }
    if (!best.has && cheapest.has) { Sol s; s.load(cheapest.p); costRepair(s, cutoff); }
    if (!best.has || elapsed() < cutoff * 0.2) {
        if (closureGreedy(true, g, 0, cutoff)) tryOrder(g, "closure");
        else if (closureGreedy(false, g, 0, cutoff)) tryOrder(g, "closure-noprune");
    }
    // Cost ILS until feasible or cutoff: kick the cheapest order, repair it, and every 50 kicks
    // restart from a noisy closure-greedy order (as solver-budget's costmin mode). The beam and
    // the per-iteration re-repair of `cheapest` were dropped: in the review's runs the beam was
    // never the first source of a feasible order, and the cap above makes kicks cheap enough
    // that this loop solved 14/27 hard runs against 4/27 for the old loop.
    if (g_ilsMode > 0 && !best.has) eliteIls(cutoff);
    int ilsRound = 0;
    unordered_set<ull> minima;  // distinct local minima reached by the ILS (statistics only)
    long long sameMin = 0;
    double tIls0 = elapsed();
    // FB_VNS=1: escalate the kick count by 2 each time the repair returns to the cheapest cost
    // (reset on a new cheapest order); FB_VNS=2 also walks: the next kick starts from the last
    // repaired order when it is within 0.05 % of the cheapest.
    int vnsK = 2; Sol walk; bool haveWalk = false;
    while (!best.has && elapsed() < cutoff && cheapest.has) {
        Sol t;
        if (g_vns == 2 && haveWalk) t = walk; else t.load(cheapest.p);
        int kicks = g_vns ? vnsK + (int)(rng() % 3) : 2 + (int)(rng() % (3 + ilsRound % 6));
        for (int q = 0; q < kicks; ++q) randomMove(t, 1 + (int)(rng() % max(1, N / 4)));
        ll before = cheapest.C;
        costRepair(t, cutoff);
        if (g_vns == 4) {  // +2 when the repair returns to the cheapest cost, -2 when it ends elsewhere
            if (cheapest.C < before) vnsK = 2;
            else if (t.C == before) vnsK = min(vnsK + 2, max(4, N / 4));
            else vnsK = max(2, vnsK - 2);
        } else if (g_vns == 3) {  // cyclic: +2 after every non-improving round, back to 2 past the cap
            if (cheapest.C < before) vnsK = 2; else { vnsK += 2; if (vnsK > max(6, min(N / 4, 40))) vnsK = 2; }
        } else if (g_vns) {
            if (cheapest.C < before) vnsK = 2; else if (t.C <= before) vnsK = min(vnsK + 2, max(4, N / 4));
            if (g_vns == 2) { haveWalk = (long double)t.C <= (long double)cheapest.C * 1.0005L; if (haveWalk) walk = t; }
        }
        ++ilsRound;
        if (g_trace || g_stats) {
            ull h = 1469598103934665603ULL; for (int x : t.p) h = (h ^ (ull)x) * 1099511628211ULL;
            minima.insert(h); if (t.C == cheapest.C) ++sameMin;
        }
        if (!best.has && ilsRound % 50 == 0 && elapsed() < cutoff) {
            vector<int> cg;
            if (closureGreedy(false, cg, 0.2, cutoff)) { Sol u; u.load(cg); costRepair(u, cutoff); }
        }
    }
    if ((g_trace || g_stats) && g_ilsMode > 0)
        fprintf(stderr, "FBOPS cnt=%lld/%lld/%lld/%lld new=%lld/%lld/%lld/%lld elite=%lld/%lld/%lld/%lld time=%.2f/%.2f/%.2f/%.2f pool=%zu\n",
                g_opCnt[0], g_opCnt[1], g_opCnt[2], g_opCnt[3], g_opNew[0], g_opNew[1], g_opNew[2], g_opNew[3],
                g_opElite[0], g_opElite[1], g_opElite[2], g_opElite[3], g_opTime[0], g_opTime[1], g_opTime[2], g_opTime[3], elites.size());
    if (g_trace || g_stats)
        fprintf(stderr, "FBSTATS ils_rounds=%d ils_time=%.3f distinct_minima=%zu returns_to_cheapest=%lld flows=%lld sidney_steps=%lld slot_calls=%lld/%lld/%lld/%lld slot_wins=%lld/%lld/%lld/%lld wr=%lld/%lld/%lld bsn=%lld/%lld cheapest_excess=%.5f%%\n",
                ilsRound, elapsed() - tIls0, minima.size(), sameMin, g_flowCalls, g_sidneyImproved,
                g_slotCalls[0], g_slotCalls[1], g_slotCalls[2], g_slotCalls[3], g_slotWins[0], g_slotWins[1], g_slotWins[2], g_slotWins[3],
                g_wrCalls, g_wrWins, g_wrFail, g_bsnCalls, g_bsnWins, cheapest.has ? 100.0 * (cheapest.C - Bud) / Bud : 99.0);
    if (g_costmin) {  // probe: cheapest cost at the cutoff and first time it reached B, then stop
        fprintf(stderr, "COSTMIN excess=%.6f t_reach_B=%.4f end=%.3f\n", cheapest.has ? 100.0 * (cheapest.C - Bud) / Bud : 99.0, g_tReachB, elapsed());
        exit(0);
    }
    return finish();
}
} // namespace fb

namespace an {
static const auto T_START = chrono::steady_clock::now();
static double elapsed() { return clockSince(T_START); }
static const char* DEFAULT_MODE = "sa";
static const double DEFAULT_T1 = 0.01;

// ---------------------------------------------------------------- input
static int N;
static ll L0, B;
static vector<ll> Qk, O, W, Pout;   // Qk in thousandths
static ll Qsum;                      // thousandths
static vector<int> Sm, Rm;           // N*N thousandths
static vector<pair<int,int>> edges;
static vector<int> lo0, hi0, lo, hi; // 1-based positions; lo/hi tightened
static vector<vector<int>> preds, succs;
static vector<bitset<512>> anc, desc_;
static vector<int> topo;

static inline int Sv(int u, int v) { return (u < 0 || v < 0) ? 0 : Sm[u * N + v]; }
static inline int Rv(int u, int v) { return (u < 0 || v < 0) ? 0 : Rm[u * N + v]; }

// ---------------------------------------------------------------- evaluator (independent)
struct Eval { bool structOk; ll cost, G, E; const char* why; };
static Eval evaluate(const vector<int>& ord) {
    WKC(11, 2 * N + edges.size());
    Eval e{false, 0, 0, 0, ""};
    if ((int)ord.size() != N) { e.why = "size"; return e; }
    vector<int> p(N, -1);
    for (int k = 0; k < N; k++) {
        int a = ord[k];
        if (a < 0 || a >= N) { e.why = "range"; return e; }
        if (p[a] >= 0) { e.why = "dup"; return e; }
        if (k + 1 < lo0[a] || k + 1 > hi0[a]) { e.why = "window"; return e; }
        p[a] = k;
    }
    for (auto& ed : edges) if (p[ed.first] >= p[ed.second]) { e.why = "prec"; return e; }
    ll ctx = L0, c = 0, g = 0, r = 0;
    for (int k = 0; k < N; k++) {
        int a = ord[k];
        c += W[a] * ctx + Pout[a] * O[a];
        ctx += O[a];
        if (k + 1 < N) { g += Sm[a * N + ord[k + 1]]; r += Rm[a * N + ord[k + 1]]; }
    }
    e.structOk = true; e.cost = c; e.G = g; e.E = r; e.why = "ok";
    return e;
}

// score key: (positive quality?, log value). For H==0 the value is -C/B-0.002E (neutral exploration).
struct Key { int pos; double v; };
static inline Key keyOf(ll G, ll C, ll E) {
    ll H = Qsum + G;
    double base = -(double)C / (double)B - 0.002 * (double)E / 1000.0;
    if (H > 0) return {1, log((double)H) + base};
    return {0, base};
}
static inline bool better(const Key& a, const Key& b) {
    if (a.pos != b.pos) return a.pos > b.pos;
    return a.v > b.v;
}
static inline double deltaLog(ll G, ll dG, ll dC, ll dE) {
    ll H = Qsum + G, H2 = H + dG;
    double rest = -(double)dC / (double)B - 0.002 * (double)dE / 1000.0;
    if (H > 0 && H2 > 0) return log1p((double)dG / (double)H) + rest;
    if (H == 0 && H2 > 0) return INFINITY;
    if (H > 0 && H2 == 0) return -INFINITY;
    return rest;
}

// ---------------------------------------------------------------- structure
static bool buildStructure() {
    preds.assign(N, {}); succs.assign(N, {});
    vector<int> indeg(N, 0);
    for (auto& e : edges) { succs[e.first].push_back(e.second); preds[e.second].push_back(e.first); indeg[e.second]++; }
    topo.clear();
    vector<int> q;
    for (int i = 0; i < N; i++) if (!indeg[i]) q.push_back(i);
    for (size_t h = 0; h < q.size(); h++) {
        int u = q[h]; topo.push_back(u);
        for (int v : succs[u]) if (--indeg[v] == 0) q.push_back(v);
    }
    if ((int)topo.size() != N) return false;
    anc.assign(N, bitset<512>()); desc_.assign(N, bitset<512>());
    for (int u : topo) for (int p : preds[u]) { anc[u] |= anc[p]; anc[u][p] = 1; }
    for (int i = N - 1; i >= 0; i--) { int u = topo[i]; for (int s : succs[u]) { desc_[u] |= desc_[s]; desc_[u][s] = 1; } }
    lo = lo0; hi = hi0;
    for (int i = 0; i < N; i++) {
        lo[i] = max(lo[i], (int)anc[i].count() + 1);
        hi[i] = min(hi[i], N - (int)desc_[i].count());
    }
    for (int u : topo) for (int p : preds[u]) lo[u] = max(lo[u], lo[p] + 1);
    for (int i = N - 1; i >= 0; i--) { int u = topo[i]; for (int s : succs[u]) hi[u] = min(hi[u], hi[s] - 1); }
    for (int i = 0; i < N; i++) if (lo[i] > hi[i]) return false;
    return true;
}

// EDF completion from slot k (0-based) given placed set. Appends completion to out (if non-null).
static bool edfComplete(const vector<char>& placed, int k, vector<int>* out) {
    static vector<int> cnt; static vector<vector<int>> bucket;
    WKC(12, 3 * N + edges.size());
    cnt.assign(N, 0); bucket.assign(N + 2, {});
    for (int v = 0; v < N; v++) if (!placed[v]) for (int p : preds[v]) if (!placed[p]) cnt[v]++;
    priority_queue<pair<int,int>, vector<pair<int,int>>, greater<pair<int,int>>> pq;
    for (int v = 0; v < N; v++) if (!placed[v] && cnt[v] == 0) {
        if (lo[v] <= k + 1) pq.push({hi[v], v}); else bucket[lo[v]].push_back(v);
    }
    for (int s = k; s < N; s++) {
        for (int v : bucket[s + 1]) pq.push({hi[v], v});
        if (pq.empty()) return false;
        auto [h, v] = pq.top(); pq.pop();
        if (h < s + 1) return false;
        if (out) out->push_back(v);
        for (int x : succs[v]) if (--cnt[x] == 0) {
            if (lo[x] <= s + 2) pq.push({hi[x], x}); else bucket[lo[x]].push_back(x);
        }
    }
    return true;
}

// Greedy constructor guarded by the EDF prefix oracle. key(x, prev, remainingO, remainingW)
static mt19937_64 rng(20260);
static inline double urand() { return (rng() >> 11) * (1.0 / 9007199254740992.0); }
static inline int irand(int n) { return (int)(rng() % (ull)n); }

static double Hest = 1;
// Saturated-slot filter (1-based slots, next slot k+1): returns d*, the first deadline whose
// slots k+1..d* are all needed by agents with hi <= d*; N if none, -1 if already dead.
static int slackFilter(const vector<char>& placed, int k, vector<int>& cnt) {
    WKC(3, 2 * N);
    cnt.assign(N + 1, 0);
    for (int v = 0; v < N; v++) if (!placed[v]) { if (hi[v] < k + 1) return -1; cnt[hi[v]]++; }
    int cum = 0;
    for (int d = k + 1; d <= N; d++) {
        cum += cnt[d];
        int sl = d - k - cum;
        if (sl < 0) return -1;
        if (sl == 0) return d;
    }
    return N;
}

// deadline: returns false (no seed) once elapsed() passes it, checked every slot.
static bool greedyConstruct(int variant, double noise, vector<int>& ord, double deadline) {
    ord.clear();
    vector<int> scnt;
    vector<char> placed(N, 0);
    vector<int> cnt(N);
    for (int v = 0; v < N; v++) cnt[v] = preds[v].size();
    ll Orem = 0, Wrem = 0;
    for (int v = 0; v < N; v++) { Orem += O[v]; Wrem += W[v]; }
    vector<double> nz(N);
    for (int v = 0; v < N; v++) nz[v] = noise > 0 ? exp(noise * (urand() * 2 - 1)) : 1.0;
    int prev = -1;
    vector<pair<double,int>> cand;
    static vector<int> need, need_st; static int stamp = 0;
    need.assign(N, 0); need_st.assign(N, 0); stamp = 0;
    for (int k = 0; k < N; k++) {
        WKC(4, 4 * N);
        if (elapsed() > deadline) return false;
        int dstar = slackFilter(placed, k, scnt);
        if (dstar < 0) return false;
        cand.clear();
        int minHi = INT_MAX;
        for (int v = 0; v < N; v++) if (!placed[v] && cnt[v] == 0 && lo[v] <= k + 1 && hi[v] >= k + 1) {
            minHi = min(minHi, hi[v]);
            if (hi[v] > dstar) continue;  // would leave a saturated deadline short of a slot
            double key;
            double ratio = (double)O[v] / (double)W[v] * nz[v];
            if (variant == 0) key = ratio;
            else if (variant == 2) { // Sidney-style look-ahead: grow a set from x by repeatedly adding
                // the best-ratio agent it releases; key = best composite ratio O(A)/W(A) seen (<= 24 steps)
                key = ratio;
                if (!succs[v].empty()) {
                    stamp++;
                    priority_queue<pair<double,int>, vector<pair<double,int>>, greater<pair<double,int>>> hq;
                    auto touch = [&](int u) {
                        for (int c : succs[u]) {
                            if (need_st[c] != stamp) { need_st[c] = stamp; need[c] = cnt[c]; }
                            if (--need[c] == 0) hq.push({(double)O[c] / (double)W[c], c});
                        }
                    };
                    touch(v);
                    double so = O[v], sw = W[v];
                    for (int st = 0; st < 24 && !hq.empty(); st++) {
                        int c = hq.top().second; hq.pop();
                        so += O[c]; sw += W[c]; key = min(key, so / sw * nz[v]);
                        WKC(13, 4 + succs[c].size());
                        touch(c);
                    }
                }
            }
            else {
                double marg = ((double)O[v] * (double)(Wrem - W[v]) - (double)W[v] * (double)(Orem - O[v])) / (double)B;
                double sc = (prev >= 0 ? (double)Sv(prev, v) / Hest - 0.002 * Rv(prev, v) / 1000.0 : 0.0);
                key = 0.5 * marg * nz[v] - sc + (noise > 0 ? 1e-3 * noise * urand() : 0);
            }
            cand.push_back({key, v});
        }
        sort(cand.begin(), cand.end());
        bool ok = false;
        for (auto& c : cand) {
            int v = c.second;
            placed[v] = 1;
            // The EDF choice (minimum deadline) keeps a completable prefix completable, so only
            // other candidates need the oracle.
            if (hi[v] == minHi || edfComplete(placed, k + 1, nullptr)) { ok = true; }
            if (ok) {
                ord.push_back(v); Orem -= O[v]; Wrem -= W[v];
                for (int x : succs[v]) cnt[x]--;
                prev = v;
                break;
            }
            placed[v] = 0;
        }
        if (!ok) return false;
    }
    return true;
}

// ---------------------------------------------------------------- state and moves
struct State {
    vector<int> ord, pos;
    ll C = 0, G = 0, E = 0;
    void init(const vector<int>& o) {
        WKC(6, N);
        ord = o; pos.assign(N, 0);
        for (int k = 0; k < N; k++) pos[ord[k]] = k;
        Eval e = evaluate(ord); C = e.cost; G = e.G; E = e.E;
    }
};

enum { OP_ADJ, OP_INS, OP_BLK, OP_ARC, OP_SWP, OP_REV, OP_N };
static const char* OPNAME[OP_N] = {"adj", "ins", "blk", "arc", "swp", "rev"};
// type 0: block (a,len) -> start t; type 1: swap(a,t); type 2: block (a,len) -> start t, reversed
struct Mv { int type; int a, len, t; ll dC, dG, dE; };

static bool evalBlock(const State& s, int a, int len, int t, Mv& mv) {
    mv.type = 0; mv.a = a; mv.len = len; mv.t = t;
    if (t == a || t < 0 || t + len > N || a < 0 || a + len > N || len < 1) return false;
    WKC(14, len + (t < a ? a - t : t - a));
    const int* o = s.ord.data();
    ll OA = 0, WA = 0;
    for (int k = 0; k < len; k++) {
        int x = o[a + k];
        if (t + k + 1 < lo0[x] || t + k + 1 > hi0[x]) return false;
        OA += O[x]; WA += W[x];
    }
    ll sO = 0, sW = 0;
    if (t < a) {
        bitset<512> u; for (int k = 0; k < len; k++) u |= anc[o[a + k]];
        for (int p = t; p < a; p++) {
            int m = o[p];
            if (u[m] || p + len + 1 > hi0[m]) return false;
            sO += O[m]; sW += W[m];
        }
        mv.dC = OA * sW - sO * WA;
    } else {
        bitset<512> u; for (int k = 0; k < len; k++) u |= desc_[o[a + k]];
        for (int p = a + len; p < t + len; p++) {
            int m = o[p];
            if (u[m] || p - len + 1 < lo0[m]) return false;
            sO += O[m]; sW += W[m];
        }
        mv.dC = sO * WA - OA * sW;
    }
    int prv = a > 0 ? o[a - 1] : -1, nxt = a + len < N ? o[a + len] : -1;
    int a0 = o[a], ae = o[a + len - 1], c, d;
    if (t < a) { c = t > 0 ? o[t - 1] : -1; d = o[t]; }
    else { c = o[t + len - 1]; d = t + len < N ? o[t + len] : -1; }
    mv.dG = (ll)-Sv(prv, a0) - Sv(ae, nxt) + Sv(prv, nxt) - Sv(c, d) + Sv(c, a0) + Sv(ae, d);
    mv.dE = (ll)-Rv(prv, a0) - Rv(ae, nxt) + Rv(prv, nxt) - Rv(c, d) + Rv(c, a0) + Rv(ae, d);
    WKC(WK_LEGAL, 1);
    return true;
}
static bool evalSwap(const State& s, int i, int j, Mv& mv) {
    mv.type = 1; mv.a = i; mv.t = j; mv.len = 1;
    if (i > j) swap(i, j), mv.a = i, mv.t = j;
    if (j < i + 2 || i < 0 || j >= N) return false;
    WKC(14, j - i);
    const int* o = s.ord.data();
    int x = o[i], y = o[j];
    if (desc_[x][y]) return false;
    if (j + 1 < lo0[x] || j + 1 > hi0[x] || i + 1 < lo0[y] || i + 1 > hi0[y]) return false;
    ll sO = 0, sW = 0;
    for (int p = i + 1; p < j; p++) {
        int m = o[p];
        if (desc_[x][m] || anc[y][m]) return false;
        sO += O[m]; sW += W[m];
    }
    mv.dC = sO * W[x] - O[x] * sW + O[y] * sW - sO * W[y] + O[y] * W[x] - O[x] * W[y];
    int p = i > 0 ? o[i - 1] : -1, n1 = o[i + 1], p2 = o[j - 1], n2 = j + 1 < N ? o[j + 1] : -1;
    mv.dG = (ll)-Sv(p, x) - Sv(x, n1) - Sv(p2, y) - Sv(y, n2) + Sv(p, y) + Sv(y, n1) + Sv(p2, x) + Sv(x, n2);
    mv.dE = (ll)-Rv(p, x) - Rv(x, n1) - Rv(p2, y) - Rv(y, n2) + Rv(p, y) + Rv(y, n1) + Rv(p2, x) + Rv(x, n2);
    WKC(WK_LEGAL, 1);
    return true;
}
// Or-opt with reversal: move block [a, a+len) to start at t (t == a: in place) and reverse it.
// Illegal if any block member is an ancestor of a later member, or a window or an exterior
// precedence breaks.
static bool evalRev(const State& s, int a, int len, int t, Mv& mv) {
    mv.type = 2; mv.a = a; mv.len = len; mv.t = t;
    if (len < 2 || t < 0 || t + len > N || a < 0 || a + len > N) return false;
    WKC(WK_MOVE_SCAN, len * len + (t < a ? a - t : t - a));
    const int* o = s.ord.data();
    ll OA = 0, WA = 0, dInt = 0, gInt = 0, eInt = 0;
    for (int k = 0; k < len; k++) {
        int x = o[a + k], slot = t + (len - 1 - k) + 1;   // 1-based slot after the move
        if (slot < lo0[x] || slot > hi0[x]) return false;
        OA += O[x]; WA += W[x];
    }
    for (int i = 0; i < len; i++) for (int j = i + 1; j < len; j++) {
        int xi = o[a + i], xj = o[a + j];
        if (anc[xj][xi]) return false;                   // xi must stay before xj
        dInt += O[xj] * W[xi] - O[xi] * W[xj];
    }
    for (int k = 0; k + 1 < len; k++) {
        int u = o[a + k], v = o[a + k + 1];
        gInt += (ll)Sv(v, u) - Sv(u, v); eInt += (ll)Rv(v, u) - Rv(u, v);
    }
    ll ext = 0, sO = 0, sW = 0;
    if (t < a) {
        bitset<512> u; for (int k = 0; k < len; k++) u |= anc[o[a + k]];
        for (int p = t; p < a; p++) {
            int m = o[p];
            if (u[m] || p + len + 1 > hi0[m]) return false;
            sO += O[m]; sW += W[m];
        }
        ext = OA * sW - sO * WA;
    } else if (t > a) {
        bitset<512> u; for (int k = 0; k < len; k++) u |= desc_[o[a + k]];
        for (int p = a + len; p < t + len; p++) {
            int m = o[p];
            if (u[m] || p - len + 1 < lo0[m]) return false;
            sO += O[m]; sW += W[m];
        }
        ext = sO * WA - OA * sW;
    }
    mv.dC = ext + dInt;
    int prv = a > 0 ? o[a - 1] : -1, nxt = a + len < N ? o[a + len] : -1;
    int a0 = o[a], ae = o[a + len - 1];
    if (t == a) {
        mv.dG = (ll)-Sv(prv, a0) - Sv(ae, nxt) + Sv(prv, ae) + Sv(a0, nxt) + gInt;
        mv.dE = (ll)-Rv(prv, a0) - Rv(ae, nxt) + Rv(prv, ae) + Rv(a0, nxt) + eInt;
    } else {
        int c, d;
        if (t < a) { c = t > 0 ? o[t - 1] : -1; d = o[t]; }
        else { c = o[t + len - 1]; d = t + len < N ? o[t + len] : -1; }
        mv.dG = (ll)-Sv(prv, a0) - Sv(ae, nxt) + Sv(prv, nxt) - Sv(c, d) + Sv(c, ae) + Sv(a0, d) + gInt;
        mv.dE = (ll)-Rv(prv, a0) - Rv(ae, nxt) + Rv(prv, nxt) - Rv(c, d) + Rv(c, ae) + Rv(a0, d) + eInt;
    }
    WKC(WK_LEGAL, 1);
    return true;
}
static void applyRaw(vector<int>& ord, const Mv& mv) {
    if (mv.type == 1) { swap(ord[mv.a], ord[mv.t]); return; }
    int a = mv.a, len = mv.len, t = mv.t;
    if (t < a) rotate(ord.begin() + t, ord.begin() + a, ord.begin() + a + len);
    else if (t > a) rotate(ord.begin() + a, ord.begin() + a + len, ord.begin() + t + len);
    if (mv.type == 2) reverse(ord.begin() + t, ord.begin() + t + len);
}
static void applyMove(State& s, const Mv& mv) {
    WKC(15, mv.type == 1 ? 4 : 2 * (abs(mv.t - mv.a) + mv.len));
    applyRaw(s.ord, mv);
    int l, r;
    if (mv.type == 1) { l = mv.a; r = mv.t; s.pos[s.ord[l]] = l; s.pos[s.ord[r]] = r; }
    else {
        l = min(mv.a, mv.t); r = max(mv.a, mv.t) + mv.len - 1;
        for (int k = l; k <= r; k++) s.pos[s.ord[k]] = k;
    }
    s.C += mv.dC; s.G += mv.dG; s.E += mv.dE;
}

static vector<vector<int>> nbSucc; // top successors by static weight among legal arcs
static vector<vector<int>> nbPred; // top predecessors by the same weight (incoming lists)
static void buildNeighbours() {
    WKC(0, 8 * N * N);
    nbSucc.assign(N, {}); nbPred.assign(N, {});
    const int K = 10;
    for (int i = 0; i < N; i++) {
        vector<pair<double,int>> v;
        for (int j = 0; j < N; j++) if (j != i) {
            if (anc[i][j]) continue;
            if ((desc_[i] & anc[j]).any()) continue;
            if (lo[j] > hi[i] + 1 || lo[i] + 1 > hi[j]) continue;
            double w = Sm[i * N + j] / Hest - 0.002 * Rm[i * N + j] / 1000.0;
            v.push_back({-w, j});
        }
        int k = min((int)v.size(), K);
        partial_sort(v.begin(), v.begin() + k, v.end());
        for (int q = 0; q < k; q++) nbSucc[i].push_back(v[q].second);
    }
    for (int j = 0; j < N; j++) {
        vector<pair<double,int>> v;
        for (int i = 0; i < N; i++) if (i != j) {
            if (anc[i][j]) continue;
            if ((desc_[i] & anc[j]).any()) continue;
            if (lo[j] > hi[i] + 1 || lo[i] + 1 > hi[j]) continue;
            double w = Sm[i * N + j] / Hest - 0.002 * Rm[i * N + j] / 1000.0;
            v.push_back({-w, i});
        }
        int k = min((int)v.size(), K);
        partial_sort(v.begin(), v.begin() + k, v.end());
        for (int q = 0; q < k; q++) nbPred[j].push_back(v[q].second);
    }
}

static double opW[OP_N] = {0.14, 0.27, 0.18, 0.20, 0.13, 0.08};
static int pickOp() {
    double r = urand(), acc = 0;
    for (int k = 0; k < OP_N; k++) { acc += opW[k]; if (r < acc) return k; }
    return OP_N - 1;
}
static int randDist() {
    if (urand() < 0.6) return 1 + irand(min(N, 10));
    return 1 + irand(N);
}
// Propose a move; returns true if structurally legal (deltas filled).
static bool propose(const State& s, int op, Mv& mv) {
    WKC(16, 6);
    mv.type = -1;
    if (N < 2) return false;
    switch (op) {
    case OP_ADJ: { int a = irand(N - 1); return evalBlock(s, a, 1, a + 1, mv); }
    case OP_INS: case OP_BLK: {
        int len = op == OP_INS ? 1 : 2 + irand(3);
        if (len >= N) return false;
        int a = irand(N - len + 1), d = randDist();
        int t = urand() < 0.5 ? a - d : a + d;
        if (t < 0 || t + len > N) t = (t < 0) ? a + d : a - d;
        if (t < 0 || t + len > N) return false;
        return evalBlock(s, a, len, t, mv);
    }
    case OP_ARC: {
        int x, y;   // try to make y follow x directly; half from outgoing, half from incoming lists
        if (urand() < 0.5) {
            x = irand(N);
            if (nbSucc[x].empty()) return false;
            y = nbSucc[x][irand(nbSucc[x].size())];
        } else {
            y = irand(N);
            if (nbPred[y].empty()) return false;
            x = nbPred[y][irand(nbPred[y].size())];
        }
        int px = s.pos[x], py = s.pos[y];
        if (py == px + 1) return false;
        int len = 1 + (urand() < 0.4 ? irand(3) : 0);
        if (py > px) {
            if (urand() < 0.5) { // move block starting at y to right after x
                if (py + len > N) len = N - py;
                return evalBlock(s, py, len, px + 1, mv);
            } else { // move block ending at x to right before y
                if (px - len + 1 < 0) len = px + 1;
                return evalBlock(s, px - len + 1, len, py - len, mv);
            }
        } else {
            if (urand() < 0.5) { // move block starting at y right after x (y before x)
                if (py + len > px) len = px - py;
                return evalBlock(s, py, len, px - len + 1, mv);
            } else { // move block ending at x to right before y
                if (px - len + 1 <= py) len = px - py;
                return evalBlock(s, px - len + 1, len, py, mv);
            }
        }
    }
    case OP_REV: {
        int len = 2 + irand(3);
        if (len > N) return false;
        int a = irand(N - len + 1), t = a;
        if (urand() >= 0.3) {
            int d = randDist();
            t = urand() < 0.5 ? a - d : a + d;
            if (t < 0 || t + len > N) t = (t < 0) ? a + d : a - d;
            if (t < 0 || t + len > N) return false;
        }
        return evalRev(s, a, len, t, mv);
    }
    case OP_SWP: {
        if (N < 3) return false;
        int i = irand(N), d = 2 + (urand() < 0.6 ? irand(min(N, 12)) : irand(N));
        int j = i + d;
        if (j >= N) { j = i - d; }
        if (j < 0) return false;
        return evalSwap(s, i, j, mv);
    }
    }
    return false;
}

// ---------------------------------------------------------------- statistics
struct Stats { ll att[OP_N] = {}, leg[OP_N] = {}, acc[OP_N] = {}, imp[OP_N] = {}; };
static Stats ST;

// ---------------------------------------------------------------- incumbent
static vector<int> bestOrd; static Key bestKey{-1, -1e300}; static bool haveBest = false;
static double tBest = -1, tFirstFeasible = -1;
static ll nPromote = 0;
static bool promote(const State& s) {
    Key k = keyOf(s.G, s.C, s.E);
    if (haveBest && !better(k, bestKey)) return false;
    Eval e = evaluate(s.ord);  // full independent verification
    if (!e.structOk || e.cost > B || e.cost != s.C || e.G != s.G || e.E != s.E) {
        fprintf(stderr, "promote: verification mismatch (%s) -- rejected\n", e.why);
        return false;
    }
    bestOrd = s.ord; bestKey = k; haveBest = true; tBest = elapsed(); nPromote++;
    if (tFirstFeasible < 0) tFirstFeasible = tBest;
    return true;
}

// ---------------------------------------------------------------- phase 1: cost repair
// Cost-only descent with kicks on structurally valid orders; returns true when Cost <= B.
static bool costRepair(State& s, double tEnd) {
    State ref = s; ll it = 0; int stall = 0; const int STALL = max(3000, 40 * N);
    while (s.C > B) {
        if ((++it & 255) == 0 && elapsed() > tEnd) break;
        Mv mv; int op = pickOp();
        if (op == OP_ARC) op = OP_INS;
        if (propose(s, op, mv) && mv.dC < 0) { applyMove(s, mv); stall = 0; }
        else if (++stall > STALL) {
            if (s.C <= ref.C) ref = s; else s = ref;
            int k = 2 + irand(5);
            for (int q = 0; q < k; q++) { Mv m2; if (propose(s, irand(2) ? OP_INS : OP_BLK, m2)) applyMove(s, m2); }
            stall = 0;
        }
    }
    if (s.C > B && ref.C < s.C) s = ref;
    return s.C <= B;
}

// ---------------------------------------------------------------- phase 2 search
static ll ITER = 0;
static bool movFeasible(const State& s, const Mv& mv) { return s.C + mv.dC <= B; }

static int descend(State& s, double tEnd, int stallLimit) {
    int stall = 0; int nimp = 0;
    while (stall < stallLimit) {
        if ((++ITER & 255) == 0 && elapsed() > tEnd) break;
        int op = pickOp(); Mv mv; ST.att[op]++;
        if (!propose(s, op, mv) || !movFeasible(s, mv)) { stall++; continue; }
        ST.leg[op]++;
        double d = deltaLog(s.G, mv.dG, mv.dC, mv.dE);
        if (d > 0) { applyMove(s, mv); ST.acc[op]++; ST.imp[op]++; stall = 0; nimp++; }
        else stall++;
    }
    return nimp;
}

static int pdKickMin = 2, pdKickMax = 6, pdStallMul = 30;
static void runPD(State cur, double tEnd) {
    int stallLimit = max(2000, pdStallMul * N);
    descend(cur, tEnd, stallLimit);
    promote(cur);
    State ref = cur;
    while (elapsed() < tEnd) {
        int k = pdKickMin + irand(pdKickMax - pdKickMin + 1);
        for (int q = 0; q < k; q++) {
            int op = pickOp(); Mv mv;
            for (int tries = 0; tries < 20; tries++) {
                if (propose(cur, op, mv) && movFeasible(cur, mv)) { applyMove(cur, mv); break; }
            }
        }
        descend(cur, tEnd, stallLimit);
        Key kc = keyOf(cur.G, cur.C, cur.E), kr = keyOf(ref.G, ref.C, ref.E);
        if (better(kc, bestKey)) promote(cur);
        if (!better(kr, kc)) ref = cur; else cur = ref;
    }
}

static double T0g = 0, T1g = 0; static int saFallback = 0; static ll nWorseSamples = 0;
static void runSA(State cur, double tEnd, double t1frac) {
    // calibration: sample strictly worsening, legal, budget-feasible, finite moves
    vector<double> w;
    for (int q = 0; q < 4000 && (int)w.size() < 400; q++) {
        Mv mv; int op = pickOp();
        if (!propose(cur, op, mv) || !movFeasible(cur, mv)) continue;
        double d = deltaLog(cur.G, mv.dG, mv.dC, mv.dE);
        if (d < 0 && isfinite(d)) w.push_back(-d);
    }
    nWorseSamples = w.size();
    if (w.size() < 30) { saFallback = 1; runPD(cur, tEnd); return; }
    nth_element(w.begin(), w.begin() + w.size() / 2, w.end());
    double m = w[w.size() / 2];
    if (!(m > 0)) { saFallback = 1; runPD(cur, tEnd); return; }
    T0g = m / log(2.0); T1g = T0g * t1frac;
    double t0 = elapsed(), T = T0g;
    Key kcur = keyOf(cur.G, cur.C, cur.E);
    promote(cur);
    while (true) {
        if ((++ITER & 255) == 0) {
            double now = elapsed();
            if (now > tEnd) break;
            double fr = (now - t0) / max(1e-9, tEnd - t0);
            T = T0g * pow(T1g / T0g, fr);
        }
        int op = pickOp(); Mv mv; ST.att[op]++;
        if (!propose(cur, op, mv) || !movFeasible(cur, mv)) continue;
        ST.leg[op]++;
        double d = deltaLog(cur.G, mv.dG, mv.dC, mv.dE);
        if (d < 0) WKC(WK_EXP, 1);
        bool acc = d >= 0 || (d > -INFINITY && urand() < exp(d / T));
        if (!acc) continue;
        applyMove(cur, mv); ST.acc[op]++;
        if (d > 0) ST.imp[op]++;
        if (d > 0) {
            kcur = keyOf(cur.G, cur.C, cur.E);
            if (better(kcur, bestKey)) promote(cur);
        }
    }
    // short final descent from the incumbent (same for both modes would be redundant for PD)
    State b; b.init(bestOrd);
    descend(b, tEnd + 0.05, max(2000, 30 * N));
    promote(b);
}

// ---------------------------------------------------------------- self test
static void selfTest(const vector<int>& start) {
    State s; s.init(start);
    ll nLegal = 0, nIll = 0, bad = 0, badIll = 0, byop[OP_N] = {};
    for (int it = 0; it < 300000; it++) {
        int op = it % OP_N; Mv mv;
        bool lg = propose(s, op, mv);
        if (mv.type < 0) continue;
        if (mv.type == 0 && (mv.t == mv.a || mv.t < 0 || mv.t + mv.len > N || mv.a < 0 || mv.a + mv.len > N)) continue;
        if (mv.type == 1 && (mv.t < mv.a + 2 || mv.t >= N)) continue;
        if (mv.type == 2 && (mv.len < 2 || mv.t < 0 || mv.t + mv.len > N || mv.a < 0 || mv.a + mv.len > N)) continue;
        vector<int> o2 = s.ord; applyRaw(o2, mv);
        Eval e = evaluate(o2);
        if (lg) {
            nLegal++; byop[op]++;
            if (!e.structOk || e.cost != s.C + mv.dC || e.G != s.G + mv.dG || e.E != s.E + mv.dE) {
                if (bad < 5) fprintf(stderr, "MISMATCH op=%s type=%d a=%d len=%d t=%d ok=%d\n", OPNAME[op], mv.type, mv.a, mv.len, mv.t, e.structOk);
                bad++;
            }
            if (urand() < 0.5 && e.structOk) applyMove(s, mv);
        } else {
            nIll++;
            if (e.structOk) { if (badIll < 5) fprintf(stderr, "FALSE-ILLEGAL op=%s a=%d len=%d t=%d\n", OPNAME[op], mv.a, mv.len, mv.t); badIll++; }
        }
    }
    fprintf(stderr, "selftest N=%d legal=%lld illegal=%lld delta_mismatch=%lld false_illegal=%lld [adj %lld ins %lld blk %lld arc %lld swp %lld rev %lld]\n",
            N, nLegal, nIll, bad, badIll, byop[0], byop[1], byop[2], byop[3], byop[4], byop[5]);
}

// ---------------------------------------------------------------- main
// ---------------------------------------------------------------- an entry
struct AnResult { bool feasible = false; vector<int> ord; int repairRounds = 0; double tStart2 = -1; };
static AnResult run(double TL, const vector<vector<int>>& extraSeeds) {
    AnResult res;
    const Instance& I = g_inst;
    N = I.N; L0 = I.L0; B = I.B;
    Qk = I.Q; O = I.O; W = I.W; Pout = I.PO;
    Qsum = 0; for (int i = 0; i < N; i++) Qsum += Qk[i];
    Sm = I.S; Rm = I.R; edges = I.edges;
    lo0.resize(N); hi0.resize(N);
    for (int i = 0; i < N; i++) { lo0[i] = I.lo[i] + 1; hi0[i] = I.hi[i] + 1; }  // 1-based here
    const char* ev;
    string mode = DEFAULT_MODE; if ((ev = getenv("ANNEAL_MODE"))) mode = ev;
    ull seed = 20260; if ((ev = getenv("MERGED_SEED"))) seed = strtoull(ev, nullptr, 10);
    rng.seed(seed);
    bool structOK = buildStructure();
    vector<int> edf;
    if (structOK) { vector<char> pl(N, 0); structOK = edfComplete(pl, 0, &edf); }
    if (!structOK) return res;
    {
        double sAvg = 0; for (size_t i = 0; i < (size_t)N * N; i++) sAvg += Sm[i];
        sAvg /= max(1, N * (N - 1));
        Hest = max(1.0, (double)Qsum + sAvg * (N - 1));
    }
    buildNeighbours();
    if (getenv("ANNEAL_SELFTEST")) selfTest(edf);
    vector<vector<int>> seeds; seeds.push_back(edf);
    for (auto& o : extraSeeds) seeds.push_back(o);
    vector<int> g;
    if (elapsed() < TL && greedyConstruct(0, 0, g, TL)) seeds.push_back(g);
    if (elapsed() < TL && greedyConstruct(1, 0, g, TL)) seeds.push_back(g);
    if (elapsed() < TL && greedyConstruct(2, 0, g, TL)) seeds.push_back(g);
    State cheapest; cheapest.init(edf);
    State startS; bool haveStart = false; Key startKey{-1, -1e300};
    for (auto& o : seeds) {
        Eval e = evaluate(o);
        if (!e.structOk) continue;  // extra seeds are re-verified against this namespace's own checks
        State s; s.init(o);
        if (s.C < cheapest.C) cheapest = s;
        if (s.C <= B) { Key k = keyOf(s.G, s.C, s.E); if (!haveStart || better(k, startKey)) { startS = s; startKey = k; haveStart = true; } }
    }
    while (!haveStart && elapsed() < TL) {
        State s = cheapest;
        if (res.repairRounds > 0) {
            vector<int> o;
            if (greedyConstruct(res.repairRounds % 2 ? 2 : 0, 0.05 * (res.repairRounds % 6), o, TL)) s.init(o);
        }
        double slice = min(TL, elapsed() + max(0.3, 0.15 * TL));
        res.repairRounds++;
        if (costRepair(s, slice)) { startS = s; haveStart = true; }
        if (s.C < cheapest.C) cheapest = s;
    }
    if (!haveStart) { res.ord = cheapest.ord; return res; }
    promote(startS);
    res.tStart2 = elapsed();
    if (mode == "pd") runPD(startS, TL);
    else runSA(startS, TL, DEFAULT_T1);
    res.feasible = haveBest; res.ord = bestOrd;
    return res;
}
} // namespace an

// ---------------------------------------------------------------- top level
static const auto PROC_START = chrono::steady_clock::now();
static double sinceStart() { return chrono::duration<double>(chrono::steady_clock::now() - PROC_START).count(); }

int main() {
    {   // read all of stdin once
        const size_t CH = 1 << 20; size_t got; vector<char> tmp(CH);
        while ((got = fread(tmp.data(), 1, CH, stdin)) > 0) g_input.insert(g_input.end(), tmp.begin(), tmp.begin() + got);
    }
    double TL = 4.4;
    if (const char* e = getenv("SB_TIME")) TL = atof(e);      // alias used by solver-budget/tests.py
    if (const char* e = getenv("MERGED_TL")) TL = atof(e);
    bool log_ = getenv("MERGED_LOG") != nullptr || getenv("SB_LOG") != nullptr;
    if (const char* e = getenv("MERGED_DETERMINISTIC")) g_det = atoi(e) != 0;
    if (g_det) {
        // Deadlines are then measured in fitted work-seconds. The safety stop keeps a machine
        // that is slower than the reference container under the 5 s limit.
        if (const char* e = getenv("MERGED_TIME_SCALE")) g_timeScale = atof(e);
        g_hardWall = TL + 0.15;
        if (const char* e = getenv("MERGED_HARD_WALL")) g_hardWall = atof(e);
    }
    WKC(17, 8 * g_input.size());  // parsing (charge kept from when both namespaces parsed it)
    bool noImprove = getenv("SB_NOIMPROVE") != nullptr;  // feasibility phase only (test harness)
    parse::read(g_input, g_inst);
    vector<char>().swap(g_input);
    int n = g_inst.N;
    if (n <= 0) { printf("\n"); return 0; }
    if (n == 1) { printf("1\n"); return 0; }
    for (int c = 0; c < WK_NCAT; ++c) g_w[c] = DET_PS[c] + DET_PS_N[c] * (ull)n / 500;

    // Phase 1: feasibility front end (also exact for N <= 9)
    fb::FbResult f;
    // The front end only runs to its cutoff when it has no feasible order (it returns as soon as
    // it finds one), and its capped cost ILS is the stronger repair, so it keeps all but 0.35 s.
    // The annealing constructors and repair then run under hard deadlines in what remains.
    if (!getenv("MERGED_NOFB")) f = fb::run(PROC_START, max(0.0, TL - 0.35));
    double tFb = sinceStart();

    // Candidate check: both independent evaluators must accept, and the budget must hold.
    auto accept = [&](const vector<int>& p, double& pts) -> bool {
        if ((int)p.size() != n) return false;
        fb::Eval a = fb::evaluate(p);
        if (!a.structural || a.C > fb::Bud) return false;
        pts = fb::pointsOf(a.G, a.C, a.E);
        return true;
    };
    vector<int> bestP; double bestPts = -1;
    if (f.hasBest) { double p; if (accept(f.best, p)) { bestP = f.best; bestPts = p; } }

    an::AnResult a;
    double tAn0 = sinceStart();
    if (!f.exact && !(noImprove && bestPts >= 0)) {
        vector<vector<int>> extra;
        if (f.hasBest) extra.push_back(f.best);
        if (f.hasCheap) extra.push_back(f.cheap);
        a = an::run(TL, extra);
        if (a.feasible) {
            an::Eval e2 = an::evaluate(a.ord);
            double p;
            if (e2.structOk && e2.cost <= an::B && accept(a.ord, p) && p > bestPts) { bestP = a.ord; bestPts = p; }
        }
    }

    const vector<int>* out = nullptr;
    bool feasible = bestPts >= 0;
    if (feasible) out = &bestP;
    else if (f.hasCheap) out = &f.cheap;
    else if (!a.ord.empty()) out = &a.ord;
    vector<int> ident;
    if (!out) { ident.resize(n); iota(ident.begin(), ident.end(), 0); out = &ident; }
    if (!feasible) fprintf(stderr, "MERGED: FEASIBILITY FAILURE, printing cheapest structural order (scores 0)\n");
    string s; s.reserve(n * 4);
    for (int k = 0; k < n; ++k) { s += to_string((*out)[k] + 1); s += (k + 1 < n ? ' ' : '\n'); }
    fwrite(s.data(), 1, s.size(), stdout);
    fflush(stdout);
    if (log_)
        fprintf(stderr, "MERGED n=%d exact=%d first_feasible_t=%.4f src=%s fb_end=%.3f an_start=%.3f sa_start=%.3f an_repair=%d feasible=%d points=%.10f end=%.3f work_s=%.3f det=%d\n",
                n, (int)f.exact, f.hasBest ? f.tFirst : (a.feasible ? an::tFirstFeasible : -1.0), f.hasBest ? f.src.c_str() : (a.feasible ? "anneal" : "none"), tFb, tAn0, a.tStart2, a.repairRounds, (int)feasible, bestPts, sinceStart(), workSeconds(), (int)g_det);
    if (getenv("MERGED_WORKDUMP")) {
        fprintf(stderr, "WORKDUMP end=%.4f n=%d", sinceStart(), n);
        for (int c = 0; c < WK_NCAT; ++c) fprintf(stderr, " %llu", g_cnt[c]);
        fprintf(stderr, "\n");
    }
    return 0;
}
