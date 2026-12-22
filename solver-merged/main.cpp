// ICPC Online Challenge 2 (2026), Problem A -- Multi-Agent Collaboration Routing.
// MERGED SOLVER (C++17): one instance on stdin, N space-separated 1-based IDs on stdout.
//
// Built from the three agent solvers in this repository:
//   namespace fb  <- solver-budget/main.cpp  (feasibility front end: window tightening, EDF,
//                    Smith, admissible pair bound, bound-guided greedy, exact-Sidney closure
//                    greedy (minimum-ratio initial sets by Dinkelbach + min cut), cost repair
//                    with block moves + window DP + chosen-slot DP, cost ILS with an adaptive
//                    kick schedule; exhaustive search for N <= 9)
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
//   AN_NORECON=1      no directed reconnection operator and no arc-list re-ranking (baseline)
//   MERGED_DETERMINISTIC=1  measure every deadline in fitted work-seconds instead of wall time:
//                     same input + seed -> same output; wall-clock safety stop at TL + 0.15 s
//                     (MERGED_HARD_WALL=<s> overrides; MERGED_TIME_SCALE=<x> scales the work clock)
//   MERGED_WORKDUMP=1 print the per-category work counters on stderr (calibration)
//   SB_SELFTEST=1 (N<=8), SB_MOVETEST=<iters>, ANNEAL_SELFTEST=1: built-in differential tests (stderr)
//   FB_NEWTEST=<iters> exact-Sidney differential test (brute force for N <= 18), then exit
//   FB_CG=<0..3>      closure target rule (2 = exact Sidney, default; 0 = one-level greedy of c34e471)
//   FB_CGFB=0         no fixpoint-rule fallback construction after the exact-Sidney one (ablation)
//   FB_RESTART=<digits> target rules cycled by the cost ILS's noisy restarts (default 20; 2 = exact only)
//   FB_VNS=0          baseline ILS kicks instead of the adaptive kick schedule (ablation)
//   FB_CSA=0          no cost-annealing stints between ILS rounds (ablation)
//   FB_CSAT=<hot>/<cold>/<first at s>/<stint s>/<gap s>  cost-annealing schedule (test knob)
//   FB_TRACE=1|2, FB_STATS=1  front-end trace / one-line statistics on stderr
//   FB_COSTMIN=1      benchmark probe: run the front end to its cutoff without stopping at
//                     feasibility, print the cheapest cost reached, exit (no order printed)
//   FB_CGBENCH=1, FB_FLOWCAL=<reps>  construction-only comparison / work-clock calibration, exit
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
typedef unsigned long long ull;

static vector<char> g_input;
static inline bool envFlag(const char* name) {
    const char* e = getenv(name);
    return e != nullptr && e[0] != '\0' && strcmp(e, "0") != 0;
}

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
static int g_cgMode = 2;   // FB_CG overrides (0 = the one-level greedy of the baseline)
static int g_cgFallback = 1;  // FB_CGFB=0 disables the mode-1 fallback construction in fb::run
static string g_restartRules = "20";  // FB_RESTART=<digits>: target rules cycled by the ILS's noisy restarts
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

// Closure-ratio (Sidney) greedy: whenever the current target group is used up, choose the next
// one with chooseTarget (default: the exact minimum-ratio O(A)/W(A) ancestor-closed set of the
// unplaced agents); schedule it first (Smith order inside), guarded by the slack filter, the
// admissible bound and the EDF prefix oracle. Position windows are outside Sidney's theory, so
// this is a heuristic order; the guards keep every prefix completable.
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

static long long g_slotCalls = 0, g_slotWins = 0;
static int g_vns = 1;    // adaptive kick schedule of the cost ILS (see fb::run); FB_VNS=0: baseline kicks
static void costRepair(Sol& s, double deadline) {
    for (int round = 0; round < 50 && elapsed() < deadline; ++round) {
        bool imp = costDescent(s, deadline);
        int b = N <= 12 ? N : 12;
        for (int st = 0; st + 1 < N && elapsed() < deadline; st += max(1, b / 2)) {
            if (windowDP(s, st, b)) imp = true;
        }
        if (s.C > Bud) {
            // Cap the failure streak: at N = 500, 2N consecutive failing 13-slot DPs made each
            // repair cost 0.1-0.4 s and starved the cost ILS (reviews/FINAL_REVIEW.md 3.1).
            int K = min(N, 13), fails = 0, maxFails = min(2 * N, 64);
            for (int t = 0; t < 4 * N && fails < maxFails && s.C > Bud && elapsed() < deadline; ++t) {
                ++g_slotCalls;
                if (randomSlotDP(s, K)) { imp = true; fails = 0; ++g_slotWins; } else ++fails;
            }
        }
        tryOrder(s.p, "repair");
        if (s.C <= Bud || !imp) break;
    }
}

// Cost-only simulated annealing from the cheapest order: single inserts and exchanges at any
// distance, legal for windows and precedence at every step. Kicks plus repair stay below cost
// barriers of about 1 % of B; this crosses them (tight windows make slots scarce, and an order
// then has to pay for an early slot before the agents that need it move in). Returns at the
// first order within budget. Otherwise the best order of the walk's cold half is repaired, even if it
// costs more than the cheapest one: it is a new basin, and repair often takes it below.
static int g_csa = 1;    // FB_CSA=0: no cost annealing
static double g_csaAt = 1, g_csaLen = 0.8, g_csaGap = 0.2;  // ILS seconds before the first stint, stint, ILS between
static double g_csaHot = 0.4, g_csaCold = 0.004;  // temperatures, in units of (cost of all pairs) / N
static void costAnneal(double deadline, double cutoff) {
    double t0 = elapsed(), span = deadline - t0;
    if (N < 3 || span < 0.02) return;
    vector<int> p = cheapest.p, bp = p;
    ll C = cheapest.C, bc = C, fix = 0;
    for (int i = 0; i < N; ++i) fix += L0 * W[i] + PO[i] * O[i];
    double unit = (double)max<ll>(1, C - fix) / N, T = unit * g_csaHot;
    ull steps = 0; bool cold = false;
    for (ull it = 0;; ++it) {
        if ((it & 1023) == 0) {
            WKC(WK_MOVE_SCAN, 110 * 1024 + 14 * steps); steps = 0;
            double x = (elapsed() - t0) / span;
            if (x >= 1) break;
            if (x > 0.5 && !cold) { cold = true; bc = LLONG_MAX; }
            T = unit * g_csaHot * pow(g_csaCold / g_csaHot, x);
        }
        ull z = rng();
        int i = (int)(((z & 0xffffffffULL) * (ull)N) >> 32), op = (int)(z >> 32) & 3, md = (int)(z >> 34) & 3;
        int d = 1 + (int)(((z >> 36) * (ull)(md == 0 ? N : md == 1 ? min(N, 40) : min(N, 10))) >> 28), j = i + d;
        if (j >= N) continue;
        int a = p[i], b = p[j], k;
        ll so = 0, sw = 0, dC;
        if (op <= 1) {           // exchange a and b, everyone between keeps their slot
            if (j > hi[a] || i < lo[b] || des[a][b]) continue;
            for (k = i + 1; k < j && !des[a][p[k]] && !des[p[k]][b]; ++k) { so += O[p[k]]; sw += W[p[k]]; }
            steps += k - i;
            if (k < j) continue;
            dC = W[a] * so - O[a] * sw + O[b] * sw - W[b] * so + O[b] * W[a] - O[a] * W[b];
        } else if (op == 2) {    // a moves right to slot j
            if (j > hi[a]) continue;
            for (k = i + 1; k <= j && !des[a][p[k]] && k - 1 >= lo[p[k]]; ++k) { so += O[p[k]]; sw += W[p[k]]; }
            steps += k - i;
            if (k <= j) continue;
            dC = W[a] * so - O[a] * sw;
        } else {                 // b moves left to slot i
            if (i < lo[b]) continue;
            for (k = j - 1; k >= i && !des[p[k]][b] && k + 1 <= hi[p[k]]; --k) { so += O[p[k]]; sw += W[p[k]]; }
            steps += j - k;
            if (k >= i) continue;
            dC = O[b] * sw - W[b] * so;
        }
        if (dC > 0 && (double)(rng() >> 11) * 0x1p-53 >= exp(-(double)dC / T)) continue;
        if (op <= 1) swap(p[i], p[j]);
        else if (op == 2) rotate(p.begin() + i, p.begin() + i + 1, p.begin() + j + 1);
        else rotate(p.begin() + i, p.begin() + j, p.begin() + j + 1);
        C += dC;
        if (C < bc) {
            bc = C; bp = p;
            if (C <= Bud) break;
        }
    }
    if (g_trace) fprintf(stderr, "TRACE t=%.4f cost-anneal %.3fs best=%+.5f%%\n", elapsed(), elapsed() - t0, 100.0 * (bc - Bud) / Bud);
    tryOrder(bp, "cost-anneal");
    if (!best.has) { Sol s; s.load(bp); costRepair(s, cutoff); }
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

// Differential tests for the exact Sidney constructor (FB_NEWTEST=<iters>, stderr):
//  - sidneyRefine vs brute force over all closed subsets of random ancestor-closed residuals
//    (N <= 18): the Dinkelbach set must be closed and its ratio equal the brute-force minimum;
//  - plain and noisy exact-Sidney closure constructions must pass the independent evaluate().
static void newTest(int iters) {
    long long sidChecked = 0, sidBad = 0, cgChecked = 0, cgBad = 0;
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
    // noisy exact-Sidney constructions must be structurally valid and agree with evaluate()
    for (int it = 0; it < min(iters, 50); ++it) {
        vector<int> g;
        if (!closureGreedy(false, g, it ? 0.3 : 0, 1e18, 2)) continue;
        ++cgChecked;
        Eval e = evaluate(g);
        if (!e.structural) ++cgBad;
    }
    fprintf(stderr, "NEWTEST n=%d sidney=%lld/%lld closure=%lld/%lld (checked/bad)\n", N, sidChecked, sidBad, cgChecked, cgBad);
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
static bool instanceLoaded = false;
static void loadInstance() {
    const Instance& I = g_inst;
    N = I.N; L0 = I.L0; Bud = I.B; M = I.M;
    Qt = I.Q; O = I.O; W = I.W; PO = I.PO;
    Qsum = 0; for (int i = 0; i < N; ++i) Qsum += Qt[i];
    Sm = I.S; Rm = I.R; edges = I.edges;
    lo0 = I.lo; hi0 = I.hi;
    instanceLoaded = true;
}
static FbResult run(chrono::steady_clock::time_point start, double cutoff) {
    FbResult res;
    T0 = start;
    if (const char* e = getenv("MERGED_SEED")) rng.seed(strtoull(e, nullptr, 10));
    if (const char* e = getenv("FB_TRACE")) g_trace = atoi(e);
    if (envFlag("FB_STATS")) g_stats = 1;
    if (envFlag("FB_COSTMIN")) g_costmin = g_stats = 1;
    if (const char* e = getenv("FB_CG")) g_cgMode = atoi(e);
    if (const char* e = getenv("FB_VNS")) g_vns = atoi(e);
    if (const char* e = getenv("FB_CSA")) g_csa = atoi(e);
    if (const char* e = getenv("FB_CSAT")) sscanf(e, "%lf/%lf/%lf/%lf/%lf", &g_csaHot, &g_csaCold, &g_csaAt, &g_csaLen, &g_csaGap);
    if (const char* e = getenv("FB_CGFB")) g_cgFallback = atoi(e);
    if (const char* e = getenv("FB_RESTART")) g_restartRules = e;
    if (!instanceLoaded) loadInstance();
    if (!buildStructure()) {
        if (envFlag("SB_LOG") || envFlag("MERGED_LOG")) fprintf(stderr, "SB structure_infeasible\n");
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
    if (envFlag("SB_SELFTEST")) selfTest();
    auto finish = [&]() {
        if (best.has) { res.hasBest = true; res.best = best.p; }
        if (cheapest.has) { res.hasCheap = true; res.cheap = cheapest.p; }
        res.tFirst = firstFeasibleT; res.src = firstFeasibleSrc;
        return res;
    };
    if (N <= 9 && !envFlag("SB_NOEXACT")) {  // exhaustive with admissible bound pruning: optimal points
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
    if (envFlag("FB_CGBENCH")) {  // construction-only comparison of the target modes (stderr)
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
        // Fallback rule. Windows are outside Sidney's theory, and on some window patterns the exact
        // minimum-ratio target builds a much worse order than the fixpoint extension rule (mode 1):
        // on the adversarial overlap_prereq instances +13 % over B against -1.4 %. Mode 1 was
        // feasible straight from construction on every instance the exact rule missed. It runs only
        // while no feasible order exists, within a quarter of the remaining front-end time.
        if (!best.has && g_cgMode == 2 && g_cgFallback) {
            double dl = elapsed() + 0.25 * max(0.0, cutoff - elapsed());
            if (g_trace) fprintf(stderr, "TRACE t=%.4f fallback-construction\n", elapsed());
            if (closureGreedy(true, g, 0, dl, 1)) tryOrder(g, "closure-fix");
            else if (closureGreedy(false, g, 0, dl, 1)) tryOrder(g, "closure-fix-noprune");
        }
    }
    // Cost ILS until feasible or cutoff: kick the cheapest order, repair it, and every 50 kicks
    // restart from a noisy closure-greedy order (as solver-budget's costmin mode). The beam and
    // the per-iteration re-repair of `cheapest` were dropped: in the review's runs the beam was
    // never the first source of a feasible order, and the cap above makes kicks cheap enough
    // that this loop solved 14/27 hard runs against 4/27 for the old loop.
    int ilsRound = 0;
    unordered_set<ull> minima;  // distinct local minima reached by the ILS (statistics only)
    long long sameMin = 0;
    double tIls0 = elapsed();
    // Kick schedule (variable-neighbourhood shaking): the kick count k starts at 2, grows by 2
    // whenever the repair falls back to the incumbent's cost (same basin), shrinks by 2 when it
    // ends in a different, worse basin (the kick is already strong enough), and resets to 2 on
    // a new cheapest order. In the baseline loop (FB_VNS=0) 93-99 % of rounds on the stuck
    // ultratight instances returned to the incumbent (experiments/advanced-feasibility/REPORT.md).
    int vnsK = 2;
    double tCsa = tIls0 + g_csaAt;  // next cost-annealing stint
    while (!best.has && elapsed() < cutoff && cheapest.has) {
        if (g_csa && elapsed() >= tCsa) {
            ll c0 = cheapest.C;
            costAnneal(min(cutoff, elapsed() + g_csaLen), cutoff);
            tCsa = elapsed() + g_csaGap;
            if (cheapest.C < c0) vnsK = 2;
            continue;
        }
        Sol t; t.load(cheapest.p);
        int kicks = g_vns ? vnsK + (int)(rng() % 3) : 2 + (int)(rng() % (3 + ilsRound % 6));
        for (int q = 0; q < kicks; ++q) randomMove(t, 1 + (int)(rng() % max(1, N / 4)));
        ll before = cheapest.C;
        costRepair(t, cutoff);
        if (g_vns) {
            if (cheapest.C < before) vnsK = 2;
            else if (t.C == before) vnsK = min(vnsK + 2, max(4, N / 4));
            else vnsK = max(2, vnsK - 2);
        }
        ++ilsRound;
        if (g_trace || g_stats) {
            ull h = 1469598103934665603ULL; for (int x : t.p) h = (h ^ (ull)x) * 1099511628211ULL;
            minima.insert(h); if (t.C == cheapest.C) ++sameMin;
        }
        if (!best.has && ilsRound % 50 == 0 && elapsed() < cutoff) {
            vector<int> cg;
            // Restarts alternate the exact rule with the one-level rule of c34e471 (FB_RESTART,
            // default "20"): noisy one-level restarts found new basins on random-structure
            // ultratight instances where exact-rule restarts stalled (REPORT.md, section 6.5).
            int rm = g_restartRules.empty() ? g_cgMode : g_restartRules[(ilsRound / 50 - 1) % g_restartRules.size()] - '0';
            if (rm < 0 || rm > 3) rm = g_cgMode;
            double dl = rm == g_cgMode ? cutoff : elapsed() + 0.25 * max(0.0, cutoff - elapsed());
            if (g_trace && rm != g_cgMode) fprintf(stderr, "TRACE t=%.4f restart-rule=%d\n", elapsed(), rm);
            if (closureGreedy(false, cg, 0.2, dl, rm)) { Sol u; u.load(cg); costRepair(u, cutoff); }
        }
    }
    if (g_trace || g_stats)
        fprintf(stderr, "FBSTATS ils_rounds=%d ils_time=%.3f distinct_minima=%zu returns_to_cheapest=%lld flows=%lld sidney_steps=%lld slot_calls=%lld slot_wins=%lld cheapest_excess=%.5f%%\n",
                ilsRound, elapsed() - tIls0, minima.size(), sameMin, g_flowCalls, g_sidneyImproved,
                g_slotCalls, g_slotWins, cheapest.has ? 100.0 * (cheapest.C - Bud) / Bud : 99.0);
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
static inline int irand(int n) { return (int)(((rng() >> 32) * (ull)n) >> 32); }  // multiply-shift: no division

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
// Move legality uses two facts about a valid order, so that no move needs a scan over the agents
// it jumps over:
//  * precedence: a block jumping left over [t, a) breaks a constraint iff some member has a
//    direct (transitively reduced) predecessor outside the block at a position >= t (any longer
//    chain from a jumped agent passes through such a predecessor); symmetrically to the right
//  * windows of the jumped agents: they all shift by len, which is legal iff none of them has
//    less than len slack on that side; the positions with slack < k (k = 1..MAXL) are kept as
//    bitsets per state, so the test is a masked scan over N/64 words
// Cost deltas use prefix sums of O and W along the order. Both are refreshed by applyMove over
// the range of positions it touches. No operator proposes blocks longer than MAXL.
static const int MAXL = 4;
static int NW = 1;                          // 64-bit words per position bitset
static vector<vector<int>> rPred, rSucc;    // transitive reduction of the precedence DAG
struct State {
    vector<int> ord, pos;
    vector<ll> PO, PW;                      // PO[k] = sum of O over ord[0..k)
    vector<ull> bR, bL;                     // layer k-1, bit p: agent at p cannot shift right/left by k
    ll C = 0, G = 0, E = 0;
    void init(const vector<int>& o) {
        WKC(6, N);
        ord = o; pos.assign(N, 0);
        PO.assign(N + 1, 0); PW.assign(N + 1, 0);
        bR.assign((size_t)MAXL * NW, 0); bL.assign((size_t)MAXL * NW, 0);
        refresh(0, N - 1);
        Eval e = evaluate(ord); C = e.cost; G = e.G; E = e.E;
    }
    void refresh(int l, int r) {  // positions l..r changed (prefix sums before l are unchanged)
        for (int w = l >> 6; w <= (r >> 6); w++) {   // one 64-position word of the bitsets at a time
            int k0 = max(l, w << 6), k1 = min(r, (w << 6) + 63);
            ull accR[MAXL] = {}, accL[MAXL] = {};
            for (int k = k0; k <= k1; k++) {
                int x = ord[k];
                pos[x] = k;
                PO[k + 1] = PO[k] + O[x]; PW[k + 1] = PW[k] + W[x];
                int sR = hi0[x] - (k + 1), sL = (k + 1) - lo0[x], b = k & 63;
                for (int q = 0; q < MAXL; q++) { accR[q] |= (ull)(sR <= q) << b; accL[q] |= (ull)(sL <= q) << b; }
            }
            ull m = (~0ULL >> (63 - (k1 & 63))) & (~0ULL << (k0 & 63));
            for (int q = 0; q < MAXL; q++) {
                ull& R_ = bR[q * NW + w]; R_ = (R_ & ~m) | accR[q];
                ull& L_ = bL[q * NW + w]; L_ = (L_ & ~m) | accL[q];
            }
        }
    }
};
static inline bool anyBit(const ull* b, int l, int r) {  // any set bit in [l, r]
    if (l > r) return false;
    int wl = l >> 6, wr = r >> 6;
    ull ml = ~0ULL << (l & 63), mr = ~0ULL >> (63 - (r & 63));
    if (wl == wr) return (b[wl] & ml & mr) != 0;
    if (b[wl] & ml) return true;
    for (int w = wl + 1; w < wr; w++) if (b[w]) return true;
    return (b[wr] & mr) != 0;
}
static inline int lastBitBelow(const ull* b, int a) {  // highest set index < a, or -1
    if (a <= 0) return -1;
    int p = a - 1, w = p >> 6;
    ull m = b[w] & (~0ULL >> (63 - (p & 63)));
    while (true) {
        if (m) return (w << 6) + 63 - __builtin_clzll(m);
        if (--w < 0) return -1;
        m = b[w];
    }
}
static inline int firstBitFrom(const ull* b, int a) {  // lowest set index >= a, or N
    if (a >= N) return N;
    int w = a >> 6;
    ull m = b[w] & (~0ULL << (a & 63));
    while (true) {
        if (m) return min(N, (w << 6) + __builtin_ctzll(m));
        if (++w >= NW) return N;
        m = b[w];
    }
}

enum { OP_ADJ, OP_INS, OP_BLK, OP_ARC, OP_SWP, OP_REV, OP_RCN, OP_N };
static const char* OPNAME[OP_N] = {"adj", "ins", "blk", "arc", "swp", "rev", "rcn"};
// type 0: block (a,len) -> start t; type 1: swap(a,t); type 2: block (a,len) -> start t, reversed
struct Mv { int type; int a, len, t; ll dC, dG, dE; };

// gain and risk matrices interleaved, so that one pair costs one cache line
struct SRp { int s, r; };
static vector<SRp> SRm;
static inline void pairAdd(int u, int v, int sg, ll& g, ll& e) {
    if (u < 0 || v < 0) return;
    const SRp& q = SRm[u * N + v];
    g += sg * q.s; e += sg * q.r;
}
// ---- fast versions: O(len * deg + N/64) legality, O(1) cost delta from prefix sums
// Exterior constraints of block [a, a+len) placed at start t (t != a): precedence with direct
// neighbours outside the block and the windows of the agents it jumps over.
static inline bool blockExteriorOk(const State& s, int a, int len, int t) {
    const int* o = s.ord.data();
    if (t < a) {
        for (int k = 0; k < len; k++) for (int p : rPred[o[a + k]]) { int q = s.pos[p]; if (q >= t && q < a) return false; }
        return !anyBit(&s.bR[(len - 1) * NW], t, a - 1);
    } else {
        for (int k = 0; k < len; k++) for (int p : rSucc[o[a + k]]) { int q = s.pos[p]; if (q >= a + len && q < t + len) return false; }
        return !anyBit(&s.bL[(len - 1) * NW], a + len, t + len - 1);
    }
}
// Exterior cost change of moving block [a, a+len) to start t (no reversal).
static inline ll blockDC(const State& s, int a, int len, int t) {
    ll OA = s.PO[a + len] - s.PO[a], WA = s.PW[a + len] - s.PW[a];
    if (t < a) { ll sO = s.PO[a] - s.PO[t], sW = s.PW[a] - s.PW[t]; return OA * sW - sO * WA; }
    ll sO = s.PO[t + len] - s.PO[a + len], sW = s.PW[t + len] - s.PW[a + len];
    return sO * WA - OA * sW;
}
// trusted: t was drawn from leftLimit/rightLimit, so the legality checks are skipped
static bool evalBlock(const State& s, int a, int len, int t, Mv& mv, bool trusted = false) {
    if (len > MAXL) return false;   // not proposed
    mv.type = 0; mv.a = a; mv.len = len; mv.t = t;
    if (t == a || t < 0 || t + len > N || a < 0 || a + len > N || len < 1) return false;
    const int* o = s.ord.data();
    if (len == 1 && (t == a + 1 || t == a - 1)) {   // adjacent exchange: one pair, two windows
        int x = o[a], y = o[t];
        if (t > a ? (desc_[x][y] || a + 2 > hi0[x] || a + 1 < lo0[y]) : (desc_[y][x] || a < lo0[x] || a + 1 > hi0[y])) return false;
    } else if (!trusted) {
        WKC(14, 4 * len + NW);
        for (int k = 0; k < len; k++) { int x = o[a + k]; if (t + k + 1 < lo0[x] || t + k + 1 > hi0[x]) return false; }
        if (!blockExteriorOk(s, a, len, t)) return false;
    }
    mv.dC = blockDC(s, a, len, t);
    int prv = a > 0 ? o[a - 1] : -1, nxt = a + len < N ? o[a + len] : -1;
    int a0 = o[a], ae = o[a + len - 1], c, d;
    if (t < a) { c = t > 0 ? o[t - 1] : -1; d = o[t]; }
    else { c = o[t + len - 1]; d = t + len < N ? o[t + len] : -1; }
    ll g = 0, e = 0;
    pairAdd(prv, a0, -1, g, e); pairAdd(ae, nxt, -1, g, e); pairAdd(prv, nxt, 1, g, e); pairAdd(c, d, -1, g, e); pairAdd(c, a0, 1, g, e); pairAdd(ae, d, 1, g, e);
    mv.dG = g; mv.dE = e;
    WKC(WK_LEGAL, 1);
    return true;
}
// known: 1 = the caller already checked x's successors, 2 = y's predecessors
static bool evalSwap(const State& s, int i, int j, Mv& mv, int known = 0) {
    mv.type = 1; mv.a = i; mv.t = j; mv.len = 1;
    if (i > j) swap(i, j), mv.a = i, mv.t = j;
    if (j < i + 2 || i < 0 || j >= N) return false;
    WKC(14, 8);
    const int* o = s.ord.data();
    int x = o[i], y = o[j];
    if (j + 1 < lo0[x] || j + 1 > hi0[x] || i + 1 < lo0[y] || i + 1 > hi0[y]) return false;
    // x jumps over (i, j]: no direct successor there; y jumps over [i, j): no direct predecessor
    if (known != 1) for (int q : rSucc[x]) if (s.pos[q] <= j) return false;
    if (known != 2) for (int q : rPred[y]) if (s.pos[q] >= i) return false;
    ll sO = s.PO[j] - s.PO[i + 1], sW = s.PW[j] - s.PW[i + 1];
    mv.dC = sO * W[x] - O[x] * sW + O[y] * sW - sO * W[y] + O[y] * W[x] - O[x] * W[y];
    int p = i > 0 ? o[i - 1] : -1, n1 = o[i + 1], p2 = o[j - 1], n2 = j + 1 < N ? o[j + 1] : -1;
    ll g = 0, e = 0;
    pairAdd(p, x, -1, g, e); pairAdd(x, n1, -1, g, e); pairAdd(p2, y, -1, g, e); pairAdd(y, n2, -1, g, e); pairAdd(p, y, 1, g, e); pairAdd(y, n1, 1, g, e); pairAdd(p2, x, 1, g, e); pairAdd(x, n2, 1, g, e);
    mv.dG = g; mv.dE = e;
    WKC(WK_LEGAL, 1);
    return true;
}
// trusted: t was drawn from leftLimit/rightLimit (the exterior constraints do not depend on the
// order inside the block), so only the members' windows and the inner order are checked
static bool evalRev(const State& s, int a, int len, int t, Mv& mv, bool trusted = false) {
    if (len > MAXL) return false;
    mv.type = 2; mv.a = a; mv.len = len; mv.t = t;
    if (len < 2 || t < 0 || t + len > N || a < 0 || a + len > N) return false;
    WKC(14, len * len + 4 * len + NW);
    const int* o = s.ord.data();
    for (int k = 0; k < len; k++) {
        int x = o[a + k], slot = t + (len - 1 - k) + 1;
        if (slot < lo0[x] || slot > hi0[x]) return false;
    }
    ll dInt = 0, gInt = 0, eInt = 0;
    for (int i = 0; i < len; i++) for (int j = i + 1; j < len; j++) {
        int xi = o[a + i], xj = o[a + j];
        if (anc[xj][xi]) return false;
        dInt += O[xj] * W[xi] - O[xi] * W[xj];
    }
    if (t != a && !trusted && !blockExteriorOk(s, a, len, t)) return false;
    for (int k = 0; k + 1 < len; k++) {
        int u = o[a + k], v = o[a + k + 1];
        pairAdd(v, u, 1, gInt, eInt); pairAdd(u, v, -1, gInt, eInt);
    }
    mv.dC = (t != a ? blockDC(s, a, len, t) : 0) + dInt;
    int prv = a > 0 ? o[a - 1] : -1, nxt = a + len < N ? o[a + len] : -1;
    int a0 = o[a], ae = o[a + len - 1];
    if (t == a) {
        ll g = 0, e = 0;
        pairAdd(prv, a0, -1, g, e); pairAdd(ae, nxt, -1, g, e); pairAdd(prv, ae, 1, g, e); pairAdd(a0, nxt, 1, g, e);
        mv.dG = g + gInt; mv.dE = e + eInt;
    } else {
        int c, d;
        if (t < a) { c = t > 0 ? o[t - 1] : -1; d = o[t]; }
        else { c = o[t + len - 1]; d = t + len < N ? o[t + len] : -1; }
        ll g = 0, e = 0;
        pairAdd(prv, a0, -1, g, e); pairAdd(ae, nxt, -1, g, e); pairAdd(prv, nxt, 1, g, e); pairAdd(c, d, -1, g, e); pairAdd(c, ae, 1, g, e); pairAdd(a0, d, 1, g, e);
        mv.dG = g + gInt; mv.dE = e + eInt;
    }
    WKC(WK_LEGAL, 1);
    return true;
}
// Legal start range of block [a, a+len) without reversal, one side at a time: every t in
// [leftLimit, a) and in (a, rightLimit] passes evalBlock. Precondition: len <= MAXL.
static int leftLimit(const State& s, int a, int len) {
    WKC(14, 2 * len + NW);
    const int* o = s.ord.data();
    int L = lastBitBelow(&s.bR[(len - 1) * NW], a) + 1;
    for (int k = 0; k < len; k++) {
        int x = o[a + k];
        L = max(L, lo0[x] - 1 - k);
        for (int p : rPred[x]) { int q = s.pos[p]; if (q < a) L = max(L, q + 1); }
    }
    return L;
}
static int rightLimit(const State& s, int a, int len) {
    WKC(14, 2 * len + NW);
    const int* o = s.ord.data();
    int R = min(N, firstBitFrom(&s.bL[(len - 1) * NW], a + len)) - len;
    for (int k = 0; k < len; k++) {
        int x = o[a + k];
        R = min(R, hi0[x] - 1 - k);
        for (int p : rSucc[x]) { int q = s.pos[p]; if (q >= a + len) R = min(R, q - len); }
    }
    return R;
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
    if (mv.type == 1) { l = mv.a; r = mv.t; }
    else { l = min(mv.a, mv.t); r = max(mv.a, mv.t) + mv.len - 1; }
    s.refresh(l, r);
    s.C += mv.dC; s.G += mv.dG; s.E += mv.dE;
}

static vector<vector<int>> nbSucc; // top successors by static weight among legal arcs
static vector<vector<int>> nbPred; // top predecessors by the same weight (incoming lists)
static vector<char> nbOk;           // arc i -> j allowed by structure and windows
// Lists of the K best arcs by S/H - 0.002 R / 1000 at quality scale H. Built at H = Hest; with
// rcn on they are re-ranked at the current H every 2^20 arc proposals (the gain/risk trade-off
// moves with H).
// Duals of the assignment relaxation (each agent has one successor and one predecessor, node N is
// the open end) of the arc weights at H: the reduced cost of i -> j is the loss from forcing it.
static vector<double> dualU, dualV;
static vector<int> apSucc;      // successor of each agent in the optimal assignment (N = end)
static double arcCost(int i, int j, double H) { return i == N || j == N ? 0.0 : nbOk[i * N + j] ? -(Sm[i * N + j] / H - 2e-6 * Rm[i * N + j]) : 4.0; }
static double saEnd = 1e18, apMax = 0;   // end of the walk; longest assignment solve so far
static void assignDuals(double H) {
    double tb = elapsed();
    if (dualU.empty()) dualU.assign(N + 1, 0), dualV = dualU;
    if (tb + 3 * apMax > saEnd) return;   // keep the old duals near the end
    ll steps = 0;
    int n = N + 1; const double INF = 1e18;
    vector<double> C((size_t)n * n);
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) C[i * n + j] = i == j ? 4.0 : arcCost(i, j, H);
    vector<double> u(n + 1), v(n + 1), mn(n + 1); vector<int> p(n + 1), way(n + 1); vector<char> used(n + 1);
    for (int i = 1; i <= n; i++) {
        if (elapsed() > min(tb + 0.12, saEnd)) { apMax = 1e9; WKC(0, 2 * steps * n); return; }   // too slow here: go on without
        p[0] = i; int j0 = 0;
        fill(mn.begin(), mn.end(), INF); fill(used.begin(), used.end(), 0);
        do {
            steps++; used[j0] = 1; int i0 = p[j0], j1 = 0; double d = INF, ui = u[i0]; const double* c = &C[(size_t)(i0 - 1) * n] - 1;
            for (int j = 1; j <= n; j++) if (!used[j]) {
                double cur = c[j] - ui - v[j];
                if (cur < mn[j]) mn[j] = cur, way[j] = j0;
                if (mn[j] < d) d = mn[j], j1 = j;
            }
            for (int j = 0; j <= n; j++) if (used[j]) u[p[j]] += d, v[j] -= d; else mn[j] -= d;
            j0 = j1;
        } while (p[j0]);
        do { int j1 = way[j0]; p[j0] = p[j1]; j0 = j1; } while (j0);
    }
    WKC(0, 2 * steps * n);
    apMax = max(apMax, elapsed() - tb);
    dualU.assign(u.begin() + 1, u.end()); dualV.assign(v.begin() + 1, v.end());
    apSucc.assign(n, 0); for (int j = 1; j <= n; j++) apSucc[p[j] - 1] = j - 1;
}
static int rcMode = 1, listK = 10;  // AN_OLDLIST=1: raw arc values, uniform picks, period 2^20
static double cdW = 0.3; static unsigned rkP = 16; static int rkN = 0;   // AN_CD, AN_RKP: weight of the join cost, log2 period
static vector<float> joinC;     // (cost rise of the cheaper way to bring i directly before j)/B in the current order
static void joinCosts(const State& s) {
    joinC.assign((size_t)N * N, 0);
    for (int x = 0; x < N; x++) for (int y = 0; y < N; y++) if (nbOk[x * N + y]) {
        int px = s.pos[x], py = s.pos[y]; double a, b;
        if (px < py) {          // x right over the gap, or y left over it
            double o = (double)(s.PO[py] - s.PO[px + 1]), w = (double)(s.PW[py] - s.PW[px + 1]);
            a = o * W[x] - w * O[x]; b = w * O[y] - o * W[y];
        } else {                // x left past y and the gap, or y right past the gap and x
            double o = (double)(s.PO[px] - s.PO[py]), w = (double)(s.PW[px] - s.PW[py]);
            a = w * O[x] - o * W[x];
            o = (double)(s.PO[px + 1] - s.PO[py + 1]); w = (double)(s.PW[px + 1] - s.PW[py + 1]);
            b = o * W[y] - w * O[y];
        }
        joinC[x * N + y] = (float)(max(0.0, min(a, b)) / (double)B * cdW);
    }
}
static void rankLists(double H, const State* cs = nullptr) {
    nbSucc.assign(N, {}); nbPred.assign(N, {});
    const int K = listK;
    bool cd = cs && cdW > 0; if (cd) joinCosts(*cs);
    if (rcMode) { if ((rkN++ & 7) == 0) assignDuals(H); } else dualU.assign(N + 1, 0), dualV = dualU;
    vector<pair<double,int>> v;
    for (int i = 0; i < N; i++) {
        v.clear();
        for (int j = 0; j < N; j++) if (nbOk[i * N + j]) v.push_back({-(Sm[i * N + j] / H - 0.002 * Rm[i * N + j] / 1000.0) - dualV[j] + (cd ? joinC[i * N + j] : 0), j});
        int k = min((int)v.size(), K);
        partial_sort(v.begin(), v.begin() + k, v.end());
        for (int q = 0; q < k; q++) nbSucc[i].push_back(v[q].second);
    }
    for (int j = 0; j < N; j++) {
        v.clear();
        for (int i = 0; i < N; i++) if (nbOk[i * N + j]) v.push_back({-(Sm[i * N + j] / H - 0.002 * Rm[i * N + j] / 1000.0) - dualU[i] + (cd ? joinC[i * N + j] : 0), i});
        int k = min((int)v.size(), K);
        partial_sort(v.begin(), v.begin() + k, v.end());
        for (int q = 0; q < k; q++) nbPred[j].push_back(v[q].second);
    }
}
static void buildNeighbours() {
    WKC(0, 8 * N * N);
    NW = (N + 63) / 64;
    SRm.resize((size_t)N * N);
    for (size_t q = 0; q < (size_t)N * N; q++) SRm[q] = {Sm[q], Rm[q]};
    rPred.assign(N, {}); rSucc.assign(N, {});
    for (int u = 0; u < N; u++) {   // u -> v is implied when another direct successor reaches v
        vector<int> su = succs[u];
        sort(su.begin(), su.end()); su.erase(unique(su.begin(), su.end()), su.end());
        for (int v : su) {
            bool red = false;
            for (int w : su) if (w != v && desc_[w][v]) { red = true; break; }
            if (!red) { rSucc[u].push_back(v); rPred[v].push_back(u); }
        }
    }
    nbOk.assign((size_t)N * N, 0);   // i -> j can be adjacent: no path j ~> i or i ~> x ~> j, windows meet
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) if (j != i)
        nbOk[i * N + j] = !anc[i][j] && !(desc_[i] & anc[j]).any() && lo[j] <= hi[i] + 1 && lo[i] + 1 <= hi[j];
    if (envFlag("AN_OLDLIST")) rcMode = 0, cdW = 0, rkP = 20;
    if (const char* e = getenv("AN_CD")) cdW = atof(e);
    if (const char* e = getenv("AN_RKP")) rkP = atoi(e);
    if (const char* e = getenv("AN_K")) listK = atoi(e);
    double tq = elapsed(); rankLists(Hest);
    if (envFlag("MERGED_LOG")) fprintf(stderr, "LISTS %.4f s, assignment %.4f s\n", elapsed() - tq, apMax);
}

static int skew = 1;
static inline int pickIdx(int k) { int a = irand(k); if (skew) a = min(a, irand(k)); return a; }
static double OPW0[OP_N] = {0.14, 0.27, 0.18, 0.20, 0.13, 0.08, 0};   // rcn: set by reconInit
static double opW[OP_N] = {0.14, 0.27, 0.18, 0.20, 0.13, 0.08, 0};
struct Stats { ll att[OP_N] = {}, leg[OP_N] = {}, acc[OP_N] = {}, imp[OP_N] = {}; };
static Stats ST;
// Operator weights follow each operator's recent rate of improving moves per attempt (SA and
// descent statistics, every 65536 picks): weight = 25 % default + 75 % improvement share, with
// the mean rate as a prior worth n0 attempts, smoothed over updates. No operator drops below a
// quarter of its default weight.
static void adaptWeights() {
    static Stats last;
    ll da[OP_N], di[OP_N], tot = 0;
    for (int k = 0; k < OP_N; k++) { da[k] = ST.att[k] - last.att[k]; di[k] = ST.imp[k] - last.imp[k]; tot += da[k]; }
    last = ST;
    if (tot < 20000) return;
    ll dsum = 0; for (int k = 0; k < OP_N; k++) dsum += di[k];
    double rbar = (dsum + 1.0) / (tot + 1.0), n0 = 2000;   // prior: the mean rate, worth n0 attempts
    double tgt[OP_N], sum = 0;
    for (int k = 0; k < OP_N; k++) { tgt[k] = OPW0[k] * (di[k] + n0 * rbar) / (da[k] + n0); sum += tgt[k]; }
    if (!(sum > 0)) return;
    double z = 0;
    for (int k = 0; k < OP_N; k++) { double t = 0.25 * OPW0[k] + 0.75 * tgt[k] / sum; opW[k] = 0.7 * opW[k] + 0.3 * t; z += opW[k]; }
    for (int k = 0; k < OP_N; k++) opW[k] /= z;
}
static int pickOp() {
    static unsigned cnt = 0;
    if ((++cnt & 65535) == 0) adaptWeights();
    double r = urand(), acc = 0;
    for (int k = 0; k < OP_N; k++) { acc += opW[k]; if (r < acc) return k; }
    return OP_N - 1;
}
// ---------------------------------------------------------------- directed reconnection
// OP_RCN makes y follow x for an arc (x, y) from the neighbour lists by an orientation-preserving
// 3-opt move: two adjacent segments A M become M A. One cut is the arc, the second is fixed by it
// and the third is the best legal, budget-feasible one among up to RCAP positions:
//   x before y:  A = gap (x, y),  M = [y, k)     ->  x M A ...      (R1)
//                A = [k, x],      M = gap (x, y) ->  M A y ...      (R2)
//   y before x:  A = [y, k),      M = [k, x]     ->  ... x y ...    (R3)
// The exchange changes the cost by O(M)W(A) - O(A)W(M) and replaces three arcs (absent
// neighbours are sentinels with zero gain and risk). It is legal iff no reduced edge leads from A
// to M, every member of A can shift right by |M| and every member of M left by |A|. In R1/R2
// legality is monotone in k (the growing segment only gains members), so the scan stops at the
// first violation; in R3 every k is marked by a difference array. Exchanges with a short segment
// repeat ARC/BLK moves; exchanges of two long segments are proposed by no other operator.
static const int RCAP = 32, RGAP = 128, R3CAP = 64;   // growing segment, fixed gap (R1/R2), R3 span
static bool rcnOn = false; static unsigned nbTick = 0;
struct Tri { int a, m, e; };                     // exchange [a, m) and [m, e)
static vector<Tri> rcnBuf;
static vector<int> rcnDiff;
static void reconCands(const State& s, int px, int py, vector<Tri>& out) {
    out.clear();
    const int* o = s.ord.data();
    WKC(14, 8);
    if (py > px + 1) {
        int ga = px + 1, gb = py, gl = gb - ga;
        if (gl > RGAP) return;
        int sl[2] = {-1, -1};   // common right / left slack of the gap (capped), scanned when needed
        auto gapShift = [&](int side, int d) {   // can every gap member shift by d (side 0 right, 1 left)?
            if (d <= MAXL) return !anyBit(&(side ? s.bL : s.bR)[(d - 1) * NW], ga, gb - 1);
            if (sl[side] < 0) {
                int m = RCAP; WKC(14, gl);
                for (int p = ga; p < gb && m > MAXL; p++) { int z = o[p]; m = min(m, side ? p + 1 - lo0[z] : hi0[z] - 1 - p); }
                sl[side] = m;
            }
            return d <= sl[side];
        };
        for (int k = py + 1; k <= N && k - py <= RCAP && gapShift(0, k - py); k++) {   // R1: M = [py, k) moves left by gl
            int v = o[k - 1]; bool bad = k - gl < lo0[v];
            for (int q : rPred[v]) { int r = s.pos[q]; bad |= r >= ga && r < gb; }
            WKC(14, 2 + rPred[v].size());
            if (bad) break;
            out.push_back({ga, gb, k});
        }
        for (int k = px; k >= 0 && px + 1 - k <= RCAP && gapShift(1, px + 1 - k); k--) {   // R2: A = [k, px] moves right by gl
            int u = o[k]; bool bad = k + gl + 1 > hi0[u];
            for (int q : rSucc[u]) { int r = s.pos[q]; bad |= r >= ga && r < gb; }
            WKC(14, 2 + rSucc[u].size());
            if (bad) break;
            out.push_back({k, ga, gb});
        }
    } else if (py < px && px + 1 - py <= R3CAP) {   // R3: A = [py, k), M = [k, px], k in (py, px]
        // y stays in A and x in M for every k: their windows and direct neighbours inside the
        // span bound k first (cheap exit when nothing is left)
        int kl = max(py + 1, py + px + 2 - hi0[o[py]]), kh = min(px, px + py + 1 - lo0[o[px]]);
        for (int q : rSucc[o[py]]) { int r = s.pos[q]; if (r <= px) kl = max(kl, r + 1); }
        for (int q : rPred[o[px]]) { int r = s.pos[q]; if (r >= py) kh = min(kh, r); }
        WKC(14, 4 + rSucc[o[py]].size() + rPred[o[px]].size());
        if (kl > kh) return;
        rcnDiff.assign(px - py + 3, 0);
        auto forbid = [&](int l, int r) { l = max(l, kl); r = min(r, kh); if (l <= r) { rcnDiff[l - py]++; rcnDiff[r - py + 1]--; } };
        for (int p = py; p <= px; p++) {
            int u = o[p], lp = p;
            for (int q : rPred[u]) { int r = s.pos[q]; if (r >= py) lp = min(lp, r); }
            WKC(14, 3 + rPred[u].size());
            forbid(lp + 1, p);                                  // a pred in A, u in M
            forbid(p + 1, p + px + 1 - hi0[u]);                 // u in A shifts right by px + 1 - k
            forbid(p + py + 2 - lo0[u], p);                     // u in M shifts left by k - py
        }
        int c = 0;
        for (int k = py + 1; k <= kh; k++) { c += rcnDiff[k - py]; if (!c && k >= kl) out.push_back({py, k, px + 1}); }
    }
}
static bool proposeRecon(const State& s, Mv& mv) {
    int x, y;
    // The arc comes from an outgoing or an incoming list, as in OP_ARC; its free endpoint is the
    // better of two random agents in a tournament on their current arc (the weaker one is cut).
    double H = max(1.0, (double)(Qsum + s.G));
    if (urand() < 0.5) {
        x = irand(N);
        int x2 = irand(N);
        auto w = [&](int u) { int p = s.pos[u]; return p + 1 < N ? Sm[u * N + s.ord[p + 1]] / H - 2e-6 * Rm[u * N + s.ord[p + 1]] : 0.0; };
        if (w(x2) < w(x)) x = x2;
        if (nbSucc[x].empty()) return false;
        y = nbSucc[x][pickIdx(nbSucc[x].size())];
    } else {
        y = irand(N);
        int y2 = irand(N);
        auto w = [&](int u) { int p = s.pos[u]; return p > 0 ? Sm[s.ord[p - 1] * N + u] / H - 2e-6 * Rm[s.ord[p - 1] * N + u] : 0.0; };
        if (w(y2) < w(y)) y = y2;
        if (nbPred[y].empty()) return false;
        x = nbPred[y][pickIdx(nbPred[y].size())];
    }
    int px = s.pos[x], py = s.pos[y];
    if (py == px + 1) return false;
    reconCands(s, px, py, rcnBuf);
    const int* o = s.ord.data();
    double best = -INFINITY;
    WKC(14, 6 * rcnBuf.size());
    for (const Tri& c : rcnBuf) {
        int a = c.a, m = c.m, e = c.e;
        ll OA = s.PO[m] - s.PO[a], WA = s.PW[m] - s.PW[a], OM = s.PO[e] - s.PO[m], WM = s.PW[e] - s.PW[m];
        ll dC = OM * WA - OA * WM;
        if (s.C + dC > B) continue;
        int pa = a > 0 ? o[a - 1] : -1, nx = e < N ? o[e] : -1;
        ll g = 0, r = 0;
        pairAdd(pa, o[a], -1, g, r); pairAdd(o[m - 1], o[m], -1, g, r); pairAdd(o[e - 1], nx, -1, g, r);
        pairAdd(pa, o[m], 1, g, r); pairAdd(o[e - 1], o[a], 1, g, r); pairAdd(o[m - 1], nx, 1, g, r);
        double d = deltaLog(s.G, g, dC, r);   // the exact objective, zero-H guard included
        if (d > best) { best = d; mv.type = 0; mv.a = m; mv.len = e - m; mv.t = a; mv.dC = dC; mv.dG = g; mv.dE = r; }
    }
    if (mv.type < 0) return false;   // no budget-feasible exchange with a finite or improving delta
    WKC(WK_LEGAL, 1);
    return true;
}
// Default share of the rcn operator. AN_NORECON=1 turns off rcn and the list re-ranking
// (baseline behaviour); AN_RCNW=<w> overrides the share (test knob).
static void reconInit() {
    double w = 0.06;
    if (const char* e = getenv("AN_RCNW")) w = atof(e);
    if (envFlag("AN_NORECON")) w = 0;
    if (w <= 0) return;
    rcnOn = true;
    for (int k = 0; k < OP_N; k++) OPW0[k] = k == OP_RCN ? w : OPW0[k] * (1 - w), opW[k] = OPW0[k];
}

// Distance 1..m on one side: 60 % local (<= 10), else uniform over the whole legal side.
static inline int sideDist(int m) { return 1 + irand(urand() < 0.6 ? min(m, 10) : m); }
// Target start for block [a, a+len) on a random side of its legal range (the other side if
// that one is empty); -1 if the block cannot move.
static inline int pickTarget(const State& s, int a, int len) {
    bool left = urand() < 0.5;
    for (int side = 0; side < 2; side++, left = !left) {
        if (left) { int m = a - leftLimit(s, a, len); if (m > 0) return a - sideDist(m); }
        else { int m = rightLimit(s, a, len) - a; if (m > 0) return a + sideDist(m); }
    }
    return -1;
}
// Propose a move; returns true if structurally legal (deltas filled). Block moves draw their
// target from the block's legal range, so they are legal by construction unless the block
// cannot move at all.
static bool propose(const State& s, int op, Mv& mv) {
    WKC(16, 6); WKC(WK_MOVE_SCAN, 8 * NW);   // second charge: work-clock share of the range scans
    mv.type = -1;
    if (N < 2) return false;
    switch (op) {
    case OP_ADJ: { int a = irand(N - 1); return evalBlock(s, a, 1, a + 1, mv); }
    case OP_INS: case OP_BLK: {
        int len = op == OP_INS ? 1 : 2 + irand(3);
        if (len >= N) return false;
        int a = irand(N - len + 1), t = pickTarget(s, a, len);
        if (t < 0) return false;
        return evalBlock(s, a, len, t, mv, true);
    }
    case OP_ARC: {
        if (rcnOn && ++nbTick >= (1u << rkP)) { nbTick = 0; WKC(0, (rcMode ? 4 : 2) * N * N); rankLists(max(1.0, (double)(Qsum + s.G)), &s); }
        int x, y;   // try to make y follow x directly; half from outgoing, half from incoming lists
        if (urand() < 0.5) {
            x = irand(N);
            if (nbSucc[x].empty()) return false;
            y = nbSucc[x][pickIdx(nbSucc[x].size())];
        } else {
            y = irand(N);
            if (nbPred[y].empty()) return false;
            x = nbPred[y][pickIdx(nbPred[y].size())];
        }
        int px = s.pos[x], py = s.pos[y];
        if (py == px + 1) return false;
        int len = 1 + (urand() < 0.4 ? irand(3) : 0);
        // two ways to make y follow x: move the block starting at y to right after x, or the
        // block ending at x to right before y. Legality checks are cheap, so the second is
        // tried when the first is illegal.
        int lenY, aY, tY, lenX, aX, tX;
        if (py > px) {
            lenY = min(len, N - py); aY = py; tY = px + 1;
            lenX = min(len, px + 1); aX = px - lenX + 1; tX = py - lenX;
        } else {
            lenY = min(len, px - py); aY = py; tY = px - lenY + 1;
            lenX = min(len, px - py); aX = px - lenX + 1; tX = py;
        }
        if (urand() < 0.5) { swap(lenY, lenX); swap(aY, aX); swap(tY, tX); }
        return evalBlock(s, aY, lenY, tY, mv) || evalBlock(s, aX, lenX, tX, mv);
    }
    case OP_REV: {
        int len = 2 + irand(3);
        if (len > N) return false;
        int a = irand(N - len + 1), t = a;
        if (urand() >= 0.3) {   // range of the unreversed block; evalRev checks the inner order
            t = pickTarget(s, a, len);
            if (t < 0) t = a;
        }
        return evalRev(s, a, len, t, mv, true);
    }
    case OP_RCN: return proposeRecon(s, mv);
    case OP_SWP: {
        if (N < 3) return false;
        const int* o = s.ord.data();
        if (urand() < 0.5) {   // x = o[i] goes right to j: j < first direct successor, window
            int i = irand(N - 2), x = o[i], R = min(N - 1, hi0[x] - 1);
            for (int q : rSucc[x]) R = min(R, s.pos[q] - 1);
            int m = R - i - 1;   // j in [i+2, R]
            if (m <= 0) return false;
            return evalSwap(s, i, i + 1 + irand(urand() < 0.6 ? min(m, 12) : m), mv, 1);
        } else {               // y = o[j] goes left to i: i > last direct predecessor, window
            int j = 2 + irand(N - 2), y = o[j], L = max(0, lo0[y] - 1);
            for (int q : rPred[y]) L = max(L, s.pos[q] + 1);
            int m = j - 1 - L;   // i in [L, j-2]
            if (m <= 0) return false;
            return evalSwap(s, j - 1 - (1 + irand(urand() < 0.6 ? min(m, 12) : m)), j, mv, 2);
        }
    }
    }
    return false;
}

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
        if (op == OP_ARC || op == OP_RCN) op = OP_INS;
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
// Cost-drift control for loose budgets. With B well above the cheapest order, the walk at high
// temperature drifts to expensive orders (far more legal moves raise C than lower it) and does not
// come back as it cools; the cheaper basin with similar gain is then never visited. Probe: plain SA
// for the first DRIFT_FP of the time; if the mean rise (C - C0)/B over [FP/2, FP] (objective lost to
// cost, in log units) reaches DRIFT_TH, acceptance gets an extra cost weight (DRIFT_M0 - 1)/B that
// decays linearly to 0 at fraction DRIFT_END. Tight budgets cannot drift that far (C <= B), so they
// are unaffected. Promotion and the final result always use the true objective.
static const double DRIFT_FP = 0.1, DRIFT_TH = 0.06, DRIFT_M0 = 10, DRIFT_END = 0.85;
static int driftOn = -1; static double driftD = 0;  // diagnostics: -1 no probe, 0 off, 1 on
static void runSA(State cur, double tEnd, double t1frac) {
    saEnd = tEnd;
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
    double t0 = elapsed(), T = T0g, lam = 0, dSum = 0; ll dN = 0; const ll c0 = cur.C;
    bool probe = !envFlag("ANNEAL_NODRIFT");
    Key kcur = keyOf(cur.G, cur.C, cur.E);
    promote(cur);
    while (true) {
        if ((++ITER & 255) == 0) {
            double now = elapsed();
            if (now > tEnd) break;
            double fr = (now - t0) / max(1e-9, tEnd - t0);
            T = T0g * pow(T1g / T0g, fr);
            if (probe) {
                if (fr >= DRIFT_FP) {
                    probe = false; driftD = dN ? dSum / dN : 0.0; driftOn = driftD >= DRIFT_TH;
                } else if (fr >= 0.5 * DRIFT_FP) { dSum += (double)(cur.C - c0) / (double)B; dN++; }
            }
            lam = driftOn == 1 && fr < DRIFT_END ? (DRIFT_M0 - 1) * (1 - fr / DRIFT_END) / (double)B : 0.0;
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
    if (envFlag("MERGED_LOG")) fprintf(stderr, "ANNEAL drift D=%.4f on=%d lists=%d assignment max %.4f s\n", driftD, driftOn, rkN, apMax);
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
    fprintf(stderr, "selftest N=%d legal=%lld illegal=%lld delta_mismatch=%lld false_illegal=%lld [adj %lld ins %lld blk %lld arc %lld swp %lld rev %lld rcn %lld]\n",
            N, nLegal, nIll, bad, badIll, byop[0], byop[1], byop[2], byop[3], byop[4], byop[5], byop[6]);
    // every evaluator on random (a, len, t) against the full evaluator, the legal-range claim of
    // leftLimit/rightLimit, and the incrementally maintained state against a fresh one
    ll nCmp = 0, nCmpLegal = 0, badCmp = 0, badRange = 0, badState = 0;
    auto check = [&](bool lg, const Mv& m) -> bool {   // true if the fast verdict and deltas are right
        vector<int> o2 = s.ord; applyRaw(o2, m);
        Eval e = evaluate(o2);
        nCmp++; nCmpLegal += e.structOk;
        return lg == e.structOk && (!lg || (e.cost == s.C + m.dC && e.G == s.G + m.dG && e.E == s.E + m.dE));
    };
    for (int it = 0; it < 100000 && N >= 3; it++) {
        int len = 1 + irand(min(MAXL, N - 1)), a = irand(N - len + 1), t = irand(N - len + 1), kind = it % 3;
        Mv m; bool lg;
        if (kind == 0) { if (t == a) continue; lg = evalBlock(s, a, len, t, m); }
        else if (kind == 1) { int j = irand(N); if (j < a + 2) continue; lg = evalSwap(s, a, j, m); }
        else { if (len < 2) continue; lg = evalRev(s, a, len, t, m); }
        if (!check(lg, m)) { if (badCmp < 5) fprintf(stderr, "FAST-MISMATCH kind=%d a=%d len=%d t=%d legal=%d\n", kind, a, len, t, lg); badCmp++; }
        if (it % 199 == 0) {
            int L = leftLimit(s, a, len), R = rightLimit(s, a, len);
            for (int u = 0; u + len <= N; u++) if (u != a) {
                Mv m3; m3.type = 0; m3.a = a; m3.len = len; m3.t = u;
                vector<int> o2 = s.ord; applyRaw(o2, m3);
                if (evaluate(o2).structOk != (u >= L && u <= R)) { if (badRange < 5) fprintf(stderr, "RANGE-MISMATCH a=%d len=%d t=%d L=%d R=%d\n", a, len, u, L, R); badRange++; }
            }
        }
        Mv mv;
        if (propose(s, irand(OP_N), mv)) applyMove(s, mv);
        if (it % 1000 == 0) {
            State f; f.init(s.ord);
            if (f.pos != s.pos || f.PO != s.PO || f.PW != s.PW || f.bR != s.bR || f.bL != s.bL || f.C != s.C || f.G != s.G || f.E != s.E) badState++;
        }
    }
    fprintf(stderr, "selftest-fast N=%d checked=%lld (legal %lld) mismatch=%lld range_mismatch=%lld state_mismatch=%lld\n", N, nCmp, nCmpLegal, badCmp, badRange, badState);
    // rcn: the candidate third cuts of reconCands against every exchange within the caps (full
    // evaluator), then the chosen move's deltas, including endpoint cuts and adjacent segments
    ll rTot = 0, rMiss = 0, rFalse = 0, rDelta = 0, rMoves = 0, B0 = B;
    for (int it = 0; it < 20000 && N >= 3; it++) {
        B = max(B0, s.C);   // the start order may be over budget; rcn only proposes C <= B
        int x = irand(N), y = irand(N);
        if (it % 4 == 0) { x = s.ord[irand(N)]; y = s.ord[min(N - 1, s.pos[x] + 2 + irand(4))]; }
        if (it % 4 == 1) { y = s.ord[irand(N)]; x = s.ord[min(N - 1, s.pos[y] + irand(3 * RCAP))]; }
        int px = s.pos[x], py = s.pos[y];
        if (x == y || py == px + 1) continue;
        vector<Tri> got, brute; reconCands(s, px, py, got);
        auto legal = [&](int a, int m, int e) { vector<int> o2 = s.ord; rotate(o2.begin() + a, o2.begin() + m, o2.begin() + e); return evaluate(o2).structOk; };
        if (py > px + 1 && py - px - 1 <= RGAP) {
            for (int k = py + 1; k <= min(N, py + RCAP); k++) if (legal(px + 1, py, k)) brute.push_back({px + 1, py, k});
            for (int k = px; k >= max(0, px + 1 - RCAP); k--) if (legal(k, px + 1, py)) brute.push_back({k, px + 1, py});
        } else if (py < px && px + 1 - py <= R3CAP) {
            for (int k = py + 1; k <= px; k++) if (legal(py, k, px + 1)) brute.push_back({py, k, px + 1});
        }
        auto key = [](const Tri& t) { return make_tuple(t.a, t.m, t.e); };
        set<tuple<int,int,int>> G, Bt;
        for (auto& t : got) G.insert(key(t));
        for (auto& t : brute) Bt.insert(key(t));
        rTot += Bt.size();
        for (auto& t : Bt) if (!G.count(t)) rMiss++;
        for (auto& t : G) if (!Bt.count(t)) { if (rFalse < 3) { vector<int> o2 = s.ord; rotate(o2.begin() + get<0>(t), o2.begin() + get<1>(t), o2.begin() + get<2>(t)); fprintf(stderr, "RCN-FALSE px=%d py=%d a=%d m=%d e=%d why=%s\n", px, py, get<0>(t), get<1>(t), get<2>(t), evaluate(o2).why); } rFalse++; }
        Mv m;
        if (propose(s, OP_RCN, m)) {
            vector<int> o2 = s.ord; applyRaw(o2, m);
            Eval e = evaluate(o2); rMoves++;
            if (!e.structOk || e.cost != s.C + m.dC || e.G != s.G + m.dG || e.E != s.E + m.dE || e.cost > B) rDelta++;
            else if (urand() < 0.3) applyMove(s, m);
        }
        if (propose(s, irand(OP_N), m)) applyMove(s, m);
    }
    B = B0;
    { State f; f.init(s.ord); if (f.pos != s.pos || f.PO != s.PO || f.PW != s.PW || f.bR != s.bR || f.bL != s.bL || f.C != s.C || f.G != s.G || f.E != s.E) badState++; }
    fprintf(stderr, "selftest-rcn N=%d cands=%lld missing=%lld false_legal=%lld moves=%lld move_mismatch=%lld state_mismatch=%lld\n", N, rTot, rMiss, rFalse, rMoves, rDelta, badState);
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
    // Singleton windows after propagation force a unique order.
    if (lo == hi && !envFlag("ANNEAL_SELFTEST")) {
        Eval forced = evaluate(edf);
        res.feasible = forced.structOk && forced.cost <= B;
        if (res.feasible) tFirstFeasible = elapsed();
        res.ord = move(edf);
        return res;
    }
    {
        double sAvg = 0; for (size_t i = 0; i < (size_t)N * N; i++) sAvg += Sm[i];
        sAvg /= max(1, N * (N - 1));
        Hest = max(1.0, (double)Qsum + sAvg * (N - 1));
    }
    saEnd = TL;
    buildNeighbours();
    if (envFlag("AN_OLDLIST")) skew = 0;
    reconInit();
    if (envFlag("ANNEAL_SELFTEST")) selfTest(edf);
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
    bool log_ = envFlag("MERGED_LOG") || envFlag("SB_LOG");
    if (envFlag("MERGED_DETERMINISTIC")) g_det = true;
    if (g_det) {
        // Deadlines are then measured in fitted work-seconds. The safety stop keeps a machine
        // that is slower than the reference container under the 5 s limit.
        if (const char* e = getenv("MERGED_TIME_SCALE")) g_timeScale = atof(e);
        g_hardWall = TL + 0.15;
        if (const char* e = getenv("MERGED_HARD_WALL")) g_hardWall = atof(e);
    }
    WKC(17, 8 * g_input.size());  // parsing (charge kept from when both namespaces parsed it)
    bool noImprove = envFlag("SB_NOIMPROVE");  // feasibility phase only (test harness)
    parse::read(g_input, g_inst);
    vector<char>().swap(g_input);
    int n = g_inst.N;
    if (n <= 0) { printf("\n"); return 0; }
    for (int c = 0; c < WK_NCAT; ++c) g_w[c] = DET_PS[c] + DET_PS_N[c] * (ull)n / 500;
    fb::loadInstance();  // populate validation state even when MERGED_NOFB skips fb::run()
    if (n == 1) {
        printf("1\n");
        fflush(stdout);
        if (log_) {
            fb::Eval e = fb::evaluate({0});
            bool ok = e.structural && e.C <= fb::Bud;
            double pts = ok ? fb::pointsOf(e.G, e.C, e.E) : -1.0;
            double tEnd = sinceStart();
            fprintf(stderr, "MERGED n=1 exact=1 first_feasible_t=%.4f src=%s fb_end=%.3f an_start=%.3f sa_start=-1.000 an_repair=0 feasible=%d points=%.10f end=%.3f work_s=%.3f det=%d\n",
                    ok ? tEnd : -1.0, ok ? "exact" : "none", tEnd, tEnd, (int)ok, pts, tEnd, workSeconds(), (int)g_det);
        }
        return 0;
    }

    // Phase 1: feasibility front end (also exact for N <= 9)
    fb::FbResult f;
    // The front end only runs to its cutoff when it has no feasible order (it returns as soon as
    // it finds one), and its capped cost ILS is the stronger repair, so it keeps all but 0.35 s.
    // The annealing constructors and repair then run under hard deadlines in what remains.
    if (!envFlag("MERGED_NOFB")) f = fb::run(PROC_START, max(0.0, TL - 0.35));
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
    if (envFlag("MERGED_WORKDUMP")) {
        fprintf(stderr, "WORKDUMP end=%.4f n=%d", sinceStart(), n);
        for (int c = 0; c < WK_NCAT; ++c) fprintf(stderr, " %llu", g_cnt[c]);
        fprintf(stderr, "\n");
    }
    return 0;
}
