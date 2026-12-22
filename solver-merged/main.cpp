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
#include <emmintrin.h>   // SSE2 only: part of every x86-64 target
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
// xoshiro256** (a fraction of mt19937_64's cost per draw); AN_BASERNG=1 restores mt19937_64, the
// linear operator pick and the exact acceptance test, i.e. the random stream of 3e2f4bb (ablation).
struct Rng {
    ull x[4] = {1, 2, 3, 4};
    void seed(ull v) {
        for (ull& w : x) { v += 0x9e3779b97f4a7c15ULL; ull z = v; z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL; z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL; w = z ^ (z >> 31); }
    }
    static ull rotl(ull v, int k) { return (v << k) | (v >> (64 - k)); }
    ull operator()() {
        ull r = rotl(x[1] * 5, 7) * 9, t = x[1] << 17;
        x[2] ^= x[0]; x[3] ^= x[1]; x[1] ^= x[2]; x[0] ^= x[3]; x[2] ^= t; x[3] = rotl(x[3], 45);
        return r;
    }
};
static Rng rng;
static inline double urand() { return (rng() >> 11) * (1.0 / 9007199254740992.0); }
static inline int irand(int n) { return (int)(((rng() >> 32) * (ull)n) >> 32); }  // multiply-shift: no division
// One proposal uses two draws r, q split into independent fields (rcn draws a third):
//   r: operator 10 bits | side 1 | percentage 10 | distance or list index 21 | position 22
//   q: percentage 10 bits | length 10 | fraction of the exponential variate 24 | its exponent 20
static inline int pick22(ull r, int n) { return (int)((r & 4194303) * n >> 22); }
static inline int pick21(ull r, int n) { return (int)((r >> 22 & 2097151) * n >> 21); }
static int skew = 1;     // list entries: the better of two draws (AN_OLDLIST=1: uniform)
static inline int pickNb(ull r, int n) { return skew ? min((int)((r >> 22 & 1023) * n >> 10), (int)((r >> 32 & 2047) * n >> 11)) : pick21(r, n); }
static inline int side1(ull r) { return r >> 53 & 1; }
static inline int pct10(ull r) { return r >> 43 & 1023; }
static inline int len3(ull q) { return (int)((q >> 44 & 1023) * 3 >> 10); }
// -ln(u) for u uniform on (0, 1]: k ln 2 + F, k geometric (trailing zeros), F = -ln(1 - f / 2)
static double lnTab[258];
static inline double expVar(ull q) {
    unsigned lo = (unsigned)q; int k = __builtin_ctz(lo | 1u << 20), i = q >> 36 & 255;
    return k * 0.6931471805599453 + lnTab[i] + (int)(q >> 20 & 65535) * (1 / 65536.0) * (lnTab[i + 1] - lnTab[i]);
}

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
// Cost deltas use prefix sums of O and W along the order (both below 2^25). No operator proposes
// blocks longer than MAXL, except OP_RCN. Everything the annealer reads per position is a flat array
// in State; a move is a rotation of these arrays, done 16 bytes at a time.
#define INL static inline __attribute__((always_inline))   // the whole proposal is one inlined function
static const int MAXL = 4, PAD = 8, CAP = 512 + 2 * PAD;
static int NW = 1;                          // 64-bit words per position bitset
// Gain and risk of a pair packed into 30 bits (S << 13 | R; S <= 100000 and R <= 1000 thousandths), so
// sums of up to 8 pairs stay separable in 64 bits; bit 31: the first agent must precede the second.
// Row and column N are a sentinel (no neighbour) with zero gain and risk.
static unsigned SRm[501 * 501];
static const unsigned SRB = 0x3fffffffu;
static inline ull srq(int u, int v) { return SRm[u * (N + 1) + v] & SRB; }
struct Ag { unsigned short b[3]; };         // agent u: rAdj[b[0], b[1]) = direct predecessors, [b[1], b[2]) = successors
static Ag agL[512];
// Transitive reduction of the precedence DAG. Every list has a positive length divisible by 2, or by 4
// on denser graphs (fewer mispredicted loop exits): predecessor lists are padded with agent N + 1
// (position -1), successor lists with N + 2 (position N).
static short rAdj[2 * 5000 + 4096];
struct Adj { const short *b_, *e_; const short* begin() const { return b_; } const short* end() const { return e_; } size_t size() const { return e_ - b_; } };
static inline Adj rPred(int u) { return {rAdj + agL[u].b[0], rAdj + agL[u].b[1]}; }
static inline Adj rSucc(int u) { return {rAdj + agL[u].b[1], rAdj + agL[u].b[2]}; }
static bool hasWin = true;                  // some agent has a position window
typedef int V4 __attribute__((vector_size(16)));
typedef short V8 __attribute__((vector_size(16)));
template <class V> static inline V ld(const void* p) { V v; memcpy(&v, p, 16); return v; }
template <class V> static inline void st(void* p, V v) { memcpy(p, &v, 16); }
// Exchange [l, m) and [m, e) in three arrays at once, 16 bytes at a time; cx and cy are added to the
// elements of the first and second part. Bytes that a last step touches outside its range are saved
// and written back.
template <class V, class T> INL void rot3(T* p0, T* p1, T* p2, int l, int m, int e, V cx0, V cy0, V cx1, V cy1) {
    const int K = 16 / sizeof(T); int lx = m - l, ly = e - m, up = ly <= lx, n = up ? ly : lx, from = up ? m : l, to = up ? l : l + ly;
    V b0[CAP / K], b1[CAP / K], b2[CAP / K], a0 = up ? cy0 : cx0, a1 = up ? cy1 : cx1, s0, s1, s2;
    for (int k = 0, j = 0; k < n; k += K, j++) { b0[j] = ld<V>(p0 + from + k) + a0; b1[j] = ld<V>(p1 + from + k) + a1; b2[j] = ld<V>(p2 + from + k); }
    if (up) {
        int z = l + n - K; s0 = ld<V>(p0 + z); s1 = ld<V>(p1 + z); s2 = ld<V>(p2 + z);
        for (int k = m - K; k > l - K; k -= K) { st(p0 + k + n, ld<V>(p0 + k) + cx0); st(p1 + k + n, ld<V>(p1 + k) + cx1); st(p2 + k + n, ld<V>(p2 + k)); }
        st(p0 + z, s0); st(p1 + z, s1); st(p2 + z, s2);
    } else {
        s0 = ld<V>(p0 + to); s1 = ld<V>(p1 + to); s2 = ld<V>(p2 + to);
        for (int k = m; k < e; k += K) { st(p0 + k - n, ld<V>(p0 + k) + cy0); st(p1 + k - n, ld<V>(p1 + k) + cy1); st(p2 + k - n, ld<V>(p2 + k)); }
        st(p0 + to, s0); st(p1 + to, s1); st(p2 + to, s2);
    }
    s0 = ld<V>(p0 + to + n); s1 = ld<V>(p1 + to + n); s2 = ld<V>(p2 + to + n);
    for (int k = 0, j = 0; k < n; k += K, j++) { st(p0 + to + k, b0[j]); st(p1 + to + k, b1[j]); st(p2 + to + k, b2[j]); }
    st(p0 + to + n, s0); st(p1 + to + n, s1); st(p2 + to + n, s2);
}
struct State {
    // per position k, offset PAD: agent, its window (w[1] first, w[0] last position), O and W prefix sums over [0, k), packed
    // pair (k-1, k); o(-1) = o(N) = N (sentinel)
    short ob[CAP], w[2][CAP], pos[CAP];
    int po[CAP], pw[CAP]; unsigned ab[CAP];
    // layer k-1, bit p: the agent at p cannot shift right by k; layer MAXL+k-1, bit 511-p: it cannot
    // shift left by k. 32 groups of 16 bits; nz: which groups of a layer are not empty.
    unsigned short bits[2 * MAXL][32]; unsigned nz[2 * MAXL];
    ll C = 0, G = 0, E = 0;
    vector<int> ord() const { return vector<int>(ob + PAD, ob + PAD + N); }
    void init(const vector<int>& o) {
        WKC(6, N);
        memset((void*)this, 0, sizeof *this);
        ob[PAD - 1] = (short)N; for (int k = 0; k < PAD; k++) ob[PAD + N + k] = (short)N;
        pos[N + 1] = -1; pos[N + 2] = (short)N;
        for (int k = 0; k < N; k++) {
            int x = o[k]; ob[PAD + k] = (short)x; pos[x] = (short)k; w[1][PAD + k] = (short)(lo0[x] - 1); w[0][PAD + k] = (short)(hi0[x] - 1);
            po[PAD + k + 1] = po[PAD + k] + (int)O[x]; pw[PAD + k + 1] = pw[PAD + k] + (int)W[x];
        }
        for (int k = 0; k <= N; k++) fix(k);
        setBits(0, N);
        Eval e = evaluate(o); C = e.cost; G = e.G; E = e.E;
    }
    void setBits(int l, int e) {   // positions [l, e) changed
        for (int g = l >> 4; g <= (e - 1) >> 4; g++) {
            const short *R = w[0] + PAD + 16 * g, *L = w[1] + PAD + 16 * g;
            unsigned a[2 * MAXL];
            __m128i k0 = _mm_add_epi16(_mm_set1_epi16((short)(16 * g)), _mm_set_epi16(7, 6, 5, 4, 3, 2, 1, 0)), k1 = _mm_add_epi16(k0, _mm_set1_epi16(8));
            __m128i x = _mm_packs_epi16(_mm_sub_epi16(ld<__m128i>(R), k0), _mm_sub_epi16(ld<__m128i>(R + 8), k1));   // slacks, saturated to 8 bits
            __m128i y = _mm_packs_epi16(_mm_sub_epi16(k0, ld<__m128i>(L)), _mm_sub_epi16(k1, ld<__m128i>(L + 8)));
            y = _mm_shuffle_epi32(_mm_shufflehi_epi16(_mm_shufflelo_epi16(y, 27), 27), 78);   // reverse the 16 bytes
            y = _mm_or_si128(_mm_slli_epi16(y, 8), _mm_srli_epi16(y, 8));
            for (int q = 0; q < MAXL; q++) {
                __m128i c = _mm_set1_epi8((char)(q + 1));
                a[q] = _mm_movemask_epi8(_mm_cmpgt_epi8(c, x)); a[MAXL + q] = _mm_movemask_epi8(_mm_cmpgt_epi8(c, y));
            }
            for (int q = 0; q < MAXL; q++) {
                unsigned u = a[q], v = a[MAXL + q];
                bits[q][g] = (unsigned short)u; nz[q] = (nz[q] & ~(1u << g)) | (unsigned)(u != 0) << g;
                bits[MAXL + q][31 - g] = (unsigned short)v; nz[MAXL + q] = (nz[MAXL + q] & ~(1u << 31 >> g)) | (unsigned)(v != 0) << 31 >> g;
            }
        }
    }
    int below(int q, int x) const {   // 1 + highest set bit of layer q below x > 0, or 0
        int c = (x - 1) >> 4;
        unsigned v = bits[q][c] & (65535u >> (-x & 15)), m = (nz[q] & ((1u << c) - 1)) | (unsigned)(v != 0) << c;
        int t = 31 - __builtin_clz(m | 1);
        return 16 * t + 31 - __builtin_clz(2 * (bits[q][t] & (65535u >> (-x & 15 & -(t == c)))) + 1);
    }
    void fix(int k) { ab[PAD + k] = SRm[ob[PAD + k - 1] * (N + 1) + ob[PAD + k]]; }
};
enum { OP_ADJ, OP_INS, OP_BLK, OP_ARC, OP_SWP, OP_REV, OP_RCN, OP_N };
static const char* OPNAME[OP_N] = {"adj", "ins", "blk", "arc", "swp", "rev", "rcn"};
// type 0: block (a,len) -> start t; type 1: swap(a,t); type 2: block (a,len) -> start t, reversed;
// type 3: exchange [t, t + front) and the later block (a,len), the agents in between keep their order
struct Mv { int type; int a, len, t; ll dC, dG, dE; int front = 0; };
// Early rejection: the annealer draws its acceptance threshold before the proposal. Since
// log(1 + x) <= x, a move with dG iH - cC dC - 2e-6 dE <= thr or dC > slack is rejected whether it is
// legal or not, so proposals may drop it before the more expensive legality tests. The default passes
// every move.
struct Filt {
    double thr = -INFINITY, iH = 0, cC = 0; ll slack = LLONG_MAX; bool pure = false;   // pure: cC = 1/B + cwX
    __attribute__((always_inline)) bool ok(const Mv& m) const { return !((m.dC > slack) | ((double)m.dG * iH - cC * (double)m.dC - 2e-6 * (double)m.dE <= thr)); }
};

// ---- fast versions: O(len * deg) legality, O(1) cost delta from prefix sums
// room: by how many positions block [a, a+len) can move to one side (left 1/0) as it is. The limits
// are the members' windows, their direct predecessors (successors) outside the block and, unless
// SOLO, the first agent on that side that cannot shift by len. Both sides run the same instructions on
// mirrored coordinates (distance from the left or the right end), since the side is a coin flip.
template <bool SOLO> INL int room(const State& s, int a, int len, int left) {
    int mk = left - 1, off = 1 + (N & mk), of2 = (N + 1 - len) & mk, lim = (a ^ mk) + of2, v = 0;
    const short *w = s.w[left] + PAD + a, *o = s.ob + PAD + a;
    if (lim <= 0) return 0;
    for (int k = 0; k < len; k++) {
        v = max(v, ((w[k] - k) ^ mk) + of2);
        const unsigned short* g = agL[o[k]].b + 1 - left;
        for (const short *p = rAdj + g[0], *e = rAdj + g[1]; p < e; p += 2) {
            int x = (s.pos[p[0]] ^ mk) + off, y = (s.pos[p[1]] ^ mk) + off;
            x &= -(x <= lim); y &= -(y <= lim); v = max(v, max(x, y));
        }
    }
    if (!SOLO) v = max(v, s.below(len - 1 + (MAXL & mk), lim + ((512 - N) & mk)) + ((N - 512) & mk));
    return lim - v;
}
static inline void setGE(Mv& mv, ull P, ull M) { mv.dG = (ll)(P >> 13) - (ll)(M >> 13); mv.dE = (ll)(P & 8191) - (ll)(M & 8191); }
// Deltas of moving block [a, a+len) to start t != a, reversed if rev (inner pairs not included).
INL void blockDelta(const State& s, int a, int len, int t, bool rev, Mv& mv) {
    const short* o = s.ob + PAD; const int *PO = s.po + PAD, *PW = s.pw + PAD; const unsigned* A = s.ab + PAD;
    int R = t > a, b = a + len, ct = t + (len & -R), e = a + (len & -R), x = o[rev ? b - 1 : a], y = o[rev ? a : b - 1];
    mv.dC = (ll)(PO[b] - PO[a]) * (PW[e] - PW[ct]) - (ll)(PO[e] - PO[ct]) * (PW[b] - PW[a]);
    setGE(mv, srq(o[a - 1], o[b]) + srq(o[ct - 1], x) + srq(y, o[ct]), (ull)(A[a] & SRB) + (A[b] & SRB) + (A[ct] & SRB));
}
// trusted: t was drawn from the block's room, so the legality checks are skipped
INL bool evalBlock(const State& s, int a, int len, int t, Mv& mv, bool trusted = false) {
    if (len > MAXL) return false;   // not proposed
    mv.type = 0; mv.a = a; mv.len = len; mv.t = t;
    if (!trusted && (t == a || t < 0 || t + len > N || a < 0 || a + len > N || len < 1 || abs(t - a) > room<false>(s, a, len, t < a))) return false;
    blockDelta(s, a, len, t, false, mv);
    return true;
}
// known: 1 = the caller already checked that x can go to j, 2 = that y can go to i
INL bool evalSwap(const State& s, int i, int j, Mv& mv, int known = 0, const Filt& f = Filt()) {
    mv.type = 1; mv.a = i; mv.t = j; mv.len = 1;
    if (j < i + 2 || i < 0 || j >= N) return false;
    const short* o = s.ob + PAD; const int *PO = s.po + PAD, *PW = s.pw + PAD; const unsigned* A = s.ab + PAD;
    int x = o[i], y = o[j], c = known == 2;
    ll sO = PO[j] - PO[i + 1], sW = PW[j] - PW[i + 1], Ox = PO[i + 1] - PO[i], Wx = PW[i + 1] - PW[i], Oy = PO[j + 1] - PO[j], Wy = PW[j + 1] - PW[j];
    mv.dC = sO * (Wx - Wy) + (Oy - Ox) * sW + Oy * Wx - Ox * Wy;
    setGE(mv, srq(o[i - 1], y) + srq(y, o[i + 1]) + srq(o[j - 1], x) + srq(x, o[j + 1]), (ull)(A[i] & SRB) + (A[i + 1] & SRB) + (A[j] & SRB) + (A[j + 1] & SRB));
    return f.ok(mv) && room<true>(s, c ? i : j, 1, !c) >= j - i && (known || room<true>(s, i, 1, 0) >= j - i);
}
// t is a or within the unreversed block's room (the exterior constraints do not depend on the order
// inside the block), so only the members' windows and the inner order are checked
INL bool evalRev(const State& s, int a, int len, int t, Mv& mv) {
    if (len > MAXL) return false;
    mv.type = 2; mv.a = a; mv.len = len; mv.t = t;
    if (len < 2 || t < 0 || t + len > N || a < 0 || a + len > N) return false;
    const short* o = s.ob + PAD; const int *PO = s.po + PAD, *PW = s.pw + PAD; const unsigned* A = s.ab + PAD;
    for (int k = 0; k < len; k++) { int p = t + len - 1 - k; if (p < s.w[1][PAD + a + k] || p > s.w[0][PAD + a + k]) return false; }
    // an edge inside the block makes some adjacent pair or a pair at distance 2 or 3 ordered
    ll dInt = 0; ull P = 0, M = 0; unsigned bad = 0;
    for (int j = a + 1; j < a + len; j++) {
        dInt += (ll)(PO[j + 1] - PO[j]) * (PW[j] - PW[a]) - (ll)(PO[j] - PO[a]) * (PW[j + 1] - PW[j]);
        P += srq(o[j], o[j - 1]); M += A[j] & SRB; bad |= A[j];
        for (int i = a; i < j - 1; i++) bad |= SRm[o[i] * (N + 1) + o[j]];
    }
    if ((int)bad < 0) return false;
    if (t != a) {
        blockDelta(s, a, len, t, true, mv);
    } else {
        int b = a + len; mv.dC = 0;
        setGE(mv, srq(o[a - 1], o[b - 1]) + srq(o[a], o[b]), (ull)(A[a] & SRB) + (A[b] & SRB));
    }
    mv.dC += dInt; mv.dG += (ll)(P >> 13) - (ll)(M >> 13); mv.dE += (ll)(P & 8191) - (ll)(M & 8191);
    return true;
}
static void applyRaw(vector<int>& ord, const Mv& mv) {
    if (mv.type == 1) { swap(ord[mv.a], ord[mv.t]); return; }
    int a = mv.a, len = mv.len, t = mv.t;
    if (t < a) rotate(ord.begin() + t, ord.begin() + a, ord.begin() + a + len);
    else if (t > a) rotate(ord.begin() + a, ord.begin() + a + len, ord.begin() + t + len);
    if (mv.type == 3) rotate(ord.begin() + t + len, ord.begin() + t + len + mv.front, ord.begin() + a + len);
    if (mv.type == 2) reverse(ord.begin() + t, ord.begin() + t + len);
}
static void applyMove(State& s, const Mv& mv) {
    if (mv.type == 3) {   // two block moves; the deltas belong to the pair
        applyMove(s, Mv{0, mv.a, mv.len, mv.t, mv.dC, mv.dG, mv.dE});
        applyMove(s, Mv{0, mv.t + mv.len, mv.front, mv.a + mv.len - mv.front, 0, 0, 0});
        return;
    }
    WKC(15, mv.type == 1 ? 4 : 2 * (abs(mv.t - mv.a) + mv.len));
    short *o = s.ob + PAD, *wl = s.w[1] + PAD, *wr = s.w[0] + PAD; int *PO = s.po + PAD + 1, *PW = s.pw + PAD + 1; unsigned* A = s.ab + PAD;
    int a = mv.a, t = mv.t, len = mv.len;
    if (mv.type == 1) {
        int dO = PO[t] - PO[t - 1] - PO[a] + PO[a - 1], dW = PW[t] - PW[t - 1] - PW[a] + PW[a - 1];
        swap(o[a], o[t]); s.pos[o[a]] = (short)a; s.pos[o[t]] = (short)t;
        for (int* p : {PO, PW}) { V4 sv = ld<V4>(p + t), c = (p == PO ? dO : dW) - V4{}; for (int k = a; k < t; k += 4) st(p + k, ld<V4>(p + k) + c); st(p + t, sv); }
        s.fix(a); s.fix(a + 1); s.fix(t); s.fix(t + 1);
        swap(wl[a], wl[t]); swap(wr[a], wr[t]);
        if (hasWin) { s.setBits(a, a + 1); s.setBits(t, t + 1); }
    } else {
        int l = min(a, t), e = max(a, t) + len, m = t < a ? a : a + len;
        if (t != a) {
            int xO = PO[m - 1] - PO[l - 1], yO = PO[e - 1] - PO[m - 1], xW = PW[m - 1] - PW[l - 1], yW = PW[e - 1] - PW[m - 1];
            rot3<V8>(o, wl, wr, l, m, e, V8{}, V8{}, V8{}, V8{});
            rot3<V4>(PO, PW, (int*)A, l, m, e, yO - V4{}, -xO - V4{}, yW - V4{}, -xW - V4{});
        }
        if (mv.type == 2) {
            int tO[MAXL], tW[MAXL];
            for (int k = 0; k < len; k++) { tO[k] = PO[t + k] - PO[t + k - 1]; tW[k] = PW[t + k] - PW[t + k - 1]; }
            for (int k = 0; k + 1 < len; k++) { PO[t + k] = PO[t + k - 1] + tO[len - 1 - k]; PW[t + k] = PW[t + k - 1] + tW[len - 1 - k]; }
            reverse(o + t, o + t + len);
            for (int k = 1; k < len; k++) s.fix(t + k);
            reverse(wl + t, wl + t + len); reverse(wr + t, wr + t + len);
        }
        s.fix(l); s.fix(l + e - m); s.fix(e);
        for (int k = l; k < e; k += 4) {   // o[N..] = N is a dummy
            short* q = s.pos; const short* u = o + k;
            q[u[0]] = (short)k; q[u[1]] = (short)(k + 1); q[u[2]] = (short)(k + 2); q[u[3]] = (short)(k + 3);
        }
        if (hasWin) s.setBits(l, e);
    }
    s.C += mv.dC; s.G += mv.dG; s.E += mv.dE;
}

struct Nb { short n, v[10]; };
static Nb nbL[2][512];  // [1]: top successors, [0]: top predecessors by static weight among legal arcs
static vector<char> nbOk;           // arc i -> j allowed by structure and windows
// Lists of the K best arcs by S/H - 0.002 R / 1000 at quality scale H. Built at H = Hest; with
// rcn on they are re-ranked at the current H every 2^20 arc proposals (the gain/risk trade-off
// moves with H).
static void nbAdd(int side, int u, int v, double key) {   // keep the 10 smallest keys, ties by arrival
    static double ks[2][512][10];
    Nb& l = nbL[side][u]; double* k = ks[side][u]; int n = l.n;
    if (n < 10) l.n++; else if (!(key < k[--n])) return;
    for (; n && key < k[n - 1]; n--) k[n] = k[n - 1], l.v[n] = l.v[n - 1];
    k[n] = key; l.v[n] = (short)v;
}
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
static int rcMode = 1;  // AN_OLDLIST=1: raw arc values, uniform picks, period 2^20
static double cwX = 0;          // extra cost weight of the walk and the lists, per unit of cost (see runSA)
static double cdW = 0.3; static unsigned rkP = 17; static int rkN = 0;   // AN_CD, AN_RKP: weight of the join cost, log2 period
static vector<float> joinC;     // (cost rise of the cheaper way to bring i directly before j)/B in the current order
static void joinCosts(const State& s) {
    const int *PO = s.po + PAD, *PW = s.pw + PAD;
    joinC.assign((size_t)N * N, 0);
    for (int x = 0; x < N; x++) for (int y = 0; y < N; y++) if (nbOk[x * N + y]) {
        int px = s.pos[x], py = s.pos[y]; double a, b;
        if (px < py) {          // x right over the gap, or y left over it
            double o = (double)(PO[py] - PO[px + 1]), w = (double)(PW[py] - PW[px + 1]);
            a = o * W[x] - w * O[x]; b = w * O[y] - o * W[y];
        } else {                // x left past y and the gap, or y right past the gap and x
            double o = (double)(PO[px] - PO[py]), w = (double)(PW[px] - PW[py]);
            a = w * O[x] - o * W[x];
            o = (double)(PO[px + 1] - PO[py + 1]); w = (double)(PW[px + 1] - PW[py + 1]);
            b = o * W[y] - w * O[y];
        }
        joinC[x * N + y] = (float)(max(0.0, min(a, b)) * (cdW / (double)B + cwX));
    }
}
static void rankLists(double H, const State* cs = nullptr) {
    for (int i = 0; i < N; i++) nbL[0][i].n = nbL[1][i].n = 0;
    bool cd = cs && cdW > 0; if (cd) joinCosts(*cs);
    if (rcMode) { if ((rkN++ & 7) == 0) assignDuals(H); } else dualU.assign(N + 1, 0), dualV = dualU;
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) if (nbOk[i * N + j]) {
        double key = -(Sm[i * N + j] / H - 0.002 * Rm[i * N + j] / 1000.0) + (cd ? joinC[i * N + j] : 0);
        nbAdd(1, i, j, key - dualV[j]); nbAdd(0, j, i, key - dualU[i]);
    }
}
static void buildNeighbours() {
    WKC(0, 8 * N * N);
    NW = (N + 63) / 64;
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) SRm[i * (N + 1) + j] = (unsigned)Sm[i * N + j] << 13 | (unsigned)Rm[i * N + j] | (desc_[i][j] ? 1u << 31 : 0);
    for (int i = 0; i <= N; i++) SRm[i * (N + 1) + N] = SRm[N * (N + 1) + i] = 0;   // a refinement window may have been here
    hasWin = false;
    for (int i = 0; i < N; i++) hasWin |= lo0[i] > 1 || hi0[i] < N;
    vector<vector<int>> pr(N), sc(N);
    for (int u = 0; u < N; u++) {   // u -> v is implied when another direct successor reaches v
        vector<int> su = succs[u];
        sort(su.begin(), su.end()); su.erase(unique(su.begin(), su.end()), su.end());
        for (int v : su) {
            bool red = false;
            for (int w : su) if (w != v && desc_[w][v]) { red = true; break; }
            if (!red) { sc[u].push_back(v); pr[v].push_back(u); }
        }
    }
    int na = 0; size_t ne = 0, pad = 1;
    for (auto& v : sc) ne += v.size();
    if (4 * ne > 3 * (size_t)N) pad = 3;
    for (int u = 0; u < N; u++) {
        while (pr[u].empty() || pr[u].size() & pad) pr[u].push_back(N + 1);
        while (sc[u].empty() || sc[u].size() & pad) sc[u].push_back(N + 2);
        agL[u].b[0] = (unsigned short)na; for (int v : pr[u]) rAdj[na++] = (short)v;
        agL[u].b[1] = (unsigned short)na; for (int v : sc[u]) rAdj[na++] = (short)v;
        agL[u].b[2] = (unsigned short)na;
    }
    nbOk.assign((size_t)N * N, 0);   // i -> j can be adjacent: no path j ~> i or i ~> x ~> j, windows meet
    for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) if (j != i)
        nbOk[i * N + j] = !anc[i][j] && !(desc_[i] & anc[j]).any() && lo[j] <= hi[i] + 1 && lo[i] + 1 <= hi[j];
    if (envFlag("AN_OLDLIST")) rcMode = 0, cdW = 0, rkP = 20;
    if (const char* e = getenv("AN_CD")) cdW = atof(e);
    if (const char* e = getenv("AN_RKP")) rkP = atoi(e);
    double tq = elapsed(); rankLists(Hest);
    if (envFlag("MERGED_LOG")) fprintf(stderr, "LISTS %.4f s, assignment %.4f s\n", elapsed() - tq, apMax);
}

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
static unsigned char opTab[1024];   // operator for each of 1024 equal slices of [0, 1)
static void buildOpTab() {
    double acc = 0; int k = 0;
    for (int i = 0; i < 1024; i++) {
        while (k < OP_N - 1 && (i + 0.5) / 1024 >= acc + opW[k]) acc += opW[k++];
        opTab[i] = (unsigned char)k;
    }
}
static inline int pickOp(ull r) {
    static unsigned cnt = 0;
    if ((++cnt & 65535) == 0) { adaptWeights(); buildOpTab(); }
    return opTab[r >> 54];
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
// first violation; in R3 two sweeps over the span mark the legal k in a bit mask. Exchanges with a short segment
// repeat ARC/BLK moves; exchanges of two long segments are proposed by no other operator.
static const int RCAP = 32, RGAP = 128, R3CAP = 64;   // growing segment, fixed gap (R1/R2), R3 span
static bool rcnOn = false; static unsigned nbTick = 0;
struct Tri { int a, m, e; };                     // exchange [a, m) and [m, e)
template <class F> static inline void reconCands(const State& s, int px, int py, F out) {   // out(a, m, e) for every candidate
    const short *o = s.ob + PAD, *wl = s.w[1] + PAD, *wr = s.w[0] + PAD;
    WKC(14, 16);
    if (py > px + 1) {
        int ga = px + 1, gb = py, gl = gb - ga;
        if (gl > RGAP) return;
        int sl[2] = {-1, -1};   // common right / left slack of the gap (capped), scanned when needed
        auto gapShift = [&](int side, int d) {   // can every gap member shift by d (side 0 right, 1 left)?
            if (d <= MAXL) return side ? s.below(MAXL + d - 1, 512 - ga) <= 512 - gb : s.below(d - 1, gb) <= ga;
            if (sl[side] < 0) {
                int m = min(RCAP, side ? ga : N - gb);
                if (hasWin) for (int p = ga; p < gb && m > MAXL; p++) m = min(m, side ? p - wl[p] : wr[p] - p);
                sl[side] = m;
            }
            return d <= sl[side];
        };
        for (int k = py + 1; k <= N && k - py <= RCAP && gapShift(0, k - py); k++) {   // R1: M = [py, k) moves left by gl
            bool bad = k - 1 - gl < wl[k - 1]; Adj l = rPred(o[k - 1]);
            for (int q : l) bad |= (unsigned)(s.pos[q] - ga) < (unsigned)gl;
            if (bad) break;
            out(ga, gb, k);
        }
        for (int k = px; k >= 0 && px + 1 - k <= RCAP && gapShift(1, px + 1 - k); k--) {   // R2: A = [k, px] moves right by gl
            bool bad = k + gl > wr[k]; Adj l = rSucc(o[k]);
            for (int q : l) bad |= (unsigned)(s.pos[q] - ga) < (unsigned)gl;
            if (bad) break;
            out(k, ga, gb);
        }
    } else if (py < px && px + 1 - py <= R3CAP) {   // R3: A = [py, k), M = [k, px], k in (py, px]
        // y stays in A and x in M for every k: their windows and direct neighbours inside the
        // span bound k first (cheap exit when nothing is left)
        int kl = max(py + 1, py + px + 1 - wr[py]), kh = min(px, px + py - wl[px]);
        for (int q : rSucc(o[py])) { int r = s.pos[q]; if (r <= px) kl = max(kl, r + 1); }
        for (int q : rPred(o[px])) { int r = s.pos[q]; if (r >= py) kh = min(kh, r); }
        WKC(14, 4 + rSucc(o[py]).size() + rPred(o[px]).size());
        if (kl > kh) return;
        // k <= m for every p in M: an agent at p cannot shift left by k - py, or a pred in the span must be in M
        ull ok = 0; int m = kh;
        for (int p = px; p >= kl; p--) {
            const short *q = rAdj + agL[o[p]].b[0], *e = rAdj + agL[o[p]].b[1];
            for (; q < e; q += 2) { int x = s.pos[q[0]], y = s.pos[q[1]]; x = x < py ? m : x; y = y < py ? m : y; m = min(m, min(x, y)); }
            m = min(m, p + py - wl[p]);
            if (m < kl) break;
            ok |= (ull)(m >= p) << (p - py);
        }
        WKC(14, 2 * (px - py));
        if (!ok) return;
        if (hasWin) for (int p = py, h = 0; p < kh; p++) {   // k >= h: an agent at p, in A, cannot shift right by px + 1 - k
            h = max(h, p + px + 1 - wr[p]);
            ok &= ~((ull)(h > p + 1) << (p + 1 - py));
        }
        for (; ok; ok &= ok - 1) out(py, py + __builtin_ctzll(ok), px + 1);
    }
}
// Cross exchange: [i, k) and [j, e), both up to XCAP long, change places around the fixed middle
// [k, j), so that px and py become adjacent; out(k, e) for every legal pair of cuts.
static const int XCAP = 8;
static double crossShare = 0.47;    // of the rcn proposals (AN_CROSS)
template <class F> static inline void crossCands(const State& s, int i, int j, F out) {
    const short *o = s.ob + PAD, *wl = s.w[1] + PAD, *wr = s.w[0] + PAD;
    if (i + 1 >= j || j >= N) return;
    int end = j, slack = N;
    for (; end < min(N, j + XCAP); end++) {      // the later block moves left by j - i
        bool bad = end - (j - i) < wl[end]; Adj l = rPred(o[end]);
        for (int q : l) bad |= (unsigned)(s.pos[q] - i) < (unsigned)(j - i);
        if (bad) break;
    }
    WKC(14, 4 * (end - j) + 4);
    if (end == j) return;
    for (int k = i + 1; k < j && k <= i + XCAP; k++) {   // the earlier block moves right by e - k
        slack = min(slack, wr[k - 1] - k + 1);
        Adj l = rSucc(o[k - 1]);
        for (int q : l) { int p = s.pos[q]; if (p >= k) end = min(end, p); }
        int lim = min(end, k + slack);
        for (int e = max(j + 1, j + (k - i) - MAXL); e <= min(lim, j + (k - i) + MAXL); e++) {
            int d = (e - j) - (k - i);           // shift of the middle
            if (d > 0 ? s.below(d - 1, j) > k : d < 0 && s.below(MAXL - d - 1, 512 - k) > 512 - j) continue;
            out(k, e);
        }
    }
    WKC(14, 60);
}
// Best exchange that makes the agents at px and py adjacent, better than the filter's threshold.
INL bool bestExchange(const State& s, int px, int py, Mv& mv, const Filt& f, bool cross) {
    const short* o = s.ob + PAD; const int *PO = s.po + PAD, *PW = s.pw + PAD; const unsigned* A = s.ab + PAD;
    mv.type = -1;
    if (py == px + 1) return false;
    // The best candidate so far lies in [lo, up] (x - x^2 <= log(1 + x) <= x for x > -0.5), so the exact
    // objective is only needed when a new one falls between the bounds.
    ll H0 = Qsum + s.G;
    double lo = f.pure ? f.thr : -INFINITY, up = lo, iH = H0 > 0 ? 1.0 / (double)H0 : 1e300, iB = 1.0 / (double)B + cwX; ll slack = B - s.C; int nc = 0;
    auto consider = [&](const Mv& c) __attribute__((always_inline)) {
        double x = (double)c.dG * iH, u = x - (double)c.dC * iB - 2e-6 * (double)c.dE, l = x > -0.5 ? u - x * x : -INFINITY;
        if ((c.dC > slack) | (u <= lo)) return;
        if (l <= up) {
            l = u = deltaLog(s.G, c.dG, c.dC, c.dE) - cwX * (double)c.dC;
            if (mv.type >= 0) up = deltaLog(s.G, mv.dG, mv.dC, mv.dE) - cwX * (double)mv.dC;
            if (l <= up) return;
        }
        lo = l; up = u; mv = c;
    };
    if (cross) {
        int i = min(px + 1, py), j = max(px + 1, py);
        crossCands(s, i, j, [&](int k, int e) __attribute__((always_inline)) {
            nc++;
            ll OX = PO[k] - PO[i], WX = PW[k] - PW[i], OM = PO[j] - PO[k], WM = PW[j] - PW[k], OY = PO[e] - PO[j], WY = PW[e] - PW[j];
            Mv c{3, j, e - j, i, OY * (WX + WM) - (OX + OM) * WY + OM * WX - OX * WM, 0, 0, k - i};
            setGE(c, srq(o[i - 1], o[j]) + srq(o[e - 1], o[k]) + srq(o[j - 1], o[i]) + srq(o[k - 1], o[e]),
                  (ull)(A[i] & SRB) + (A[k] & SRB) + (A[j] & SRB) + (A[e] & SRB));
            consider(c);
        });
    } else reconCands(s, px, py, [&](int a, int m, int e) __attribute__((always_inline)) {
        nc++;
        Mv c{0, m, e - m, a, (ll)(PO[e] - PO[m]) * (PW[m] - PW[a]) - (ll)(PO[m] - PO[a]) * (PW[e] - PW[m]), 0, 0};
        setGE(c, srq(o[a - 1], o[m]) + srq(o[e - 1], o[a]) + srq(o[m - 1], o[e]), (ull)(A[a] & SRB) + (A[m] & SRB) + (A[e] & SRB));
        consider(c);
    });
    WKC(14, 8 * nc);
    return mv.type >= 0;   // else no budget-feasible exchange with a finite or improving delta
}
static int wSel = 3, xFall = 1;   // AN_WSEL (1: reduced cost, 2: third candidate), AN_XFALL
INL bool proposeRecon(const State& s, Mv& mv, ull r, const Filt& f) {
    const unsigned* A = s.ab + PAD; const short* o = s.ob + PAD;
    // The arc comes from an outgoing or an incoming list, as in OP_ARC; its free endpoint is the
    // better of two random agents in a tournament on their current arc (the weaker one is cut).
    const double H = max(1.0, (double)(Qsum + s.G)), rw = 2e-6 * H, hd = wSel & 1 ? H : 0;
    int out = side1(r), x = pick22(r, N), y = irand(N);
    auto w = [&](int u) { int k = s.pos[u] + out; unsigned v = A[k] & SRB; return (int)(v >> 13) - rw * (int)(v & 8191) + hd * (dualU[o[k - 1]] + dualV[o[k]]); };
    if (w(y) < w(x)) x = y;
    if ((wSel & 2) && pct10(r) < 640) { y = irand(N); if (w(y) < w(x)) x = y; }
    const Nb& nb = nbL[out][x];
    if (!nb.n) return false;
    y = nb.v[pickNb(r, nb.n)];
    if (!out) swap(x, y);
    if (xFall) return (urand() < crossShare && bestExchange(s, s.pos[x], s.pos[y], mv, f, true)) || bestExchange(s, s.pos[x], s.pos[y], mv, f, false);
    return bestExchange(s, s.pos[x], s.pos[y], mv, f, pct10(r) < crossShare * 1024);
}
// Default share of the rcn operator. AN_NORECON=1 turns off rcn and the list re-ranking
// (baseline behaviour); AN_RCNW=<w> overrides the share (test knob).
static void reconInit() {
    if (const char* e = getenv("AN_CROSS")) crossShare = atof(e);
    if (const char* e = getenv("AN_WSEL")) wSel = atoi(e);
    if (const char* e = getenv("AN_XFALL")) xFall = atoi(e);
    double w = 0.18;
    if (const char* e = getenv("AN_RCNW")) w = atof(e);
    if (envFlag("AN_NORECON")) w = 0;
    if (w <= 0) return;
    rcnOn = true;
    for (int k = 0; k < OP_N; k++) OPW0[k] = k == OP_RCN ? w : OPW0[k] * (1 - w), opW[k] = OPW0[k];
}

// Distance 1..m on one side: 60 % local (<= 10), else uniform over the whole legal side.
INL int sideDist(ull r, int m, int c = 10) { return 1 + pick21(r, pct10(r) < 614 ? min(m, c) : m); }
// Target start for block [a, a+len) on a random side of its legal range (the other side if
// that one is empty); -1 if the block cannot move.
INL int pickTarget(const State& s, int a, int len, ull r) {
    int left = side1(r), m = room<false>(s, a, len, left);
    if (m <= 0) { left ^= 1; m = room<false>(s, a, len, left); if (m <= 0) return -1; }
    m = sideDist(r, m); return a + (m ^ -left) + left;
}
// Propose a move; returns true if structurally legal (deltas filled). Block moves draw their
// target from the block's legal range, so they are legal by construction unless the block
// cannot move at all.
INL bool propose(const State& s, int op, Mv& mv, ull r, ull q, const Filt& f = Filt()) {
    WKC(16, 9); WKC(WK_MOVE_SCAN, 8 * NW);   // second charge: work-clock share of the range scans
    mv.type = -1;
    if (N < 2) return false;
    switch (op) {
    case OP_ADJ: {   // adjacent exchange: one pair, two windows
        int a = pick22(r, N - 1);
        mv = {0, a, 1, a + 1, 0, 0, 0};
        if ((int)(s.ab[PAD + a + 1] | (unsigned)(s.w[0][PAD + a] - a - 1) | (unsigned)(a - s.w[1][PAD + a + 1])) < 0) return false;
        return evalBlock(s, a, 1, a + 1, mv, true) && f.ok(mv);
    }
    case OP_INS: {
        int a = pick22(r, N), t = pickTarget(s, a, 1, r);
        if (t < 0) return false;
        return evalBlock(s, a, 1, t, mv, true) && f.ok(mv);
    }
    case OP_BLK: {
        int len = 2 + len3(q);
        if (len >= N) return false;
        int a = pick22(r, N - len + 1), t = pickTarget(s, a, len, r);
        if (t < 0) return false;
        return evalBlock(s, a, len, t, mv, true) && f.ok(mv);
    }
    case OP_ARC: {
        if (rcnOn && ++nbTick >= (1u << rkP)) { nbTick = 0; WKC(0, (rcMode ? 4 : 2) * N * N); rankLists(max(1.0, (double)(Qsum + s.G)), &s); }
        // try to make y follow x directly; half from outgoing, half from incoming lists
        int out = side1(r), xy[2]; xy[!out] = pick22(r, N);
        const Nb& l = nbL[out][xy[!out]];
        if (!l.n) return false;
        xy[out] = l.v[pickNb(r, l.n)];
        int px = s.pos[xy[0]], py = s.pos[xy[1]], R = -(py > px);
        if (py == px + 1) return false;
        // two ways to make y follow x: move the block starting at y to right after x, or the
        // block ending at x to right before y; the second is tried when the first is illegal.
        int len = 1 + (len3(q) & -(pct10(r) < 410)), i = q >> 63, L[2], A[2], T[2];
        L[0] = min(len, R ? N - py : px - py); A[0] = py; T[0] = px + 1 - (L[0] & ~R);
        L[1] = min(len, R ? px + 1 : px - py); A[1] = px - L[1] + 1; T[1] = py - (L[1] & R);
        Mv m2;
        evalBlock(s, A[i], L[i], T[i], mv, true); evalBlock(s, A[!i], L[!i], T[!i], m2, true);
        bool g = f.ok(mv), g2 = f.ok(m2);
        if (!(g | g2)) return false;
        if (room<false>(s, mv.a, mv.len, mv.t < mv.a) >= abs(mv.t - mv.a)) return g;
        mv = m2;
        return g2 && room<false>(s, mv.a, mv.len, mv.t < mv.a) >= abs(mv.t - mv.a);
    }
    case OP_REV: {
        int len = 2 + len3(q);
        if (len > N) return false;
        int a = pick22(r, N - len + 1), t = a;
        if (q >> 54 >= 307) {   // range of the unreversed block; evalRev checks the inner order
            t = pickTarget(s, a, len, r);
            if (t < 0) t = a;
        }
        return evalRev(s, a, len, t, mv) && f.ok(mv);
    }
    case OP_RCN: return proposeRecon(s, mv, r, f);
    case OP_SWP: {
        if (N < 3) return false;
        // an agent and one that it can pass, at distance >= 2
        int left = !side1(r), a = pick22(r, N - 2) + 2 * left, m = room<true>(s, a, 1, left) - 1;
        if (m <= 0) return false;
        m = 1 + sideDist(r, m, 12);
        return evalSwap(s, a - (m & -left), a + (m & (left - 1)), mv, 1 + left, f);
    }
    }
    return false;
}

static __attribute__((noinline)) bool prop(const State& s, int op, Mv& mv, ull r, ull q) { return propose(s, op, mv, r, q); }
static bool prop(const State& s, int op, Mv& mv) { ull r = rng(), q = rng(); return prop(s, op, mv, r, q); }

// ---------------------------------------------------------------- incumbent
static vector<int> bestOrd; static Key bestKey{-1, -1e300}; static bool haveBest = false;
static double tBest = -1, tFirstFeasible = -1;
static ll nPromote = 0;
static bool promote(const State& s) {
    Key k = keyOf(s.G, s.C, s.E);
    if (haveBest && !better(k, bestKey)) return false;
    Eval e = evaluate(s.ord());  // full independent verification
    if (!e.structOk || e.cost > B || e.cost != s.C || e.G != s.G || e.E != s.E) {
        fprintf(stderr, "promote: verification mismatch (%s) -- rejected\n", e.why);
        return false;
    }
    bestOrd = s.ord(); bestKey = k; haveBest = true; tBest = elapsed(); nPromote++;
    if (tFirstFeasible < 0) tFirstFeasible = tBest;
    return true;
}

// ---------------------------------------------------------------- phase 1: cost repair
// Cost-only descent with kicks on structurally valid orders; returns true when Cost <= B.
static bool costRepair(State& s, double tEnd) {
    State ref = s; ll it = 0; int stall = 0; const int STALL = max(3000, 40 * N);
    while (s.C > B) {
        if ((++it & 255) == 0 && elapsed() > tEnd) break;
        Mv mv; ull r = rng(), q = rng(); int op = pickOp(r);
        if (op == OP_ARC || op == OP_RCN) op = OP_INS;
        if (prop(s, op, mv, r, q) && mv.dC < 0) { applyMove(s, mv); stall = 0; }
        else if (++stall > STALL) {
            if (s.C <= ref.C) ref = s; else s = ref;
            int k = 2 + irand(5);
            for (int z = 0; z < k; z++) { Mv m2; if (prop(s, irand(2) ? OP_INS : OP_BLK, m2)) applyMove(s, m2); }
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
        ull r = rng(), q = rng(); int op = pickOp(r); Mv mv; ST.att[op]++;
        if (!prop(s, op, mv, r, q) || !movFeasible(s, mv)) { stall++; continue; }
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
            int op = pickOp(rng()); Mv mv;
            for (int tries = 0; tries < 20; tries++) {
                if (prop(cur, op, mv) && movFeasible(cur, mv)) { applyMove(cur, mv); break; }
            }
        }
        descend(cur, tEnd, stallLimit);
        Key kc = keyOf(cur.G, cur.C, cur.E), kr = keyOf(ref.G, ref.C, ref.E);
        if (better(kc, bestKey)) promote(cur);
        if (!better(kr, kc)) ref = cur; else cur = ref;
    }
}

// ---------------------------------------------------------------- window refinement
// Once the walk is frozen, the rest of the time re-anneals windows of 60 consecutive positions of
// the incumbent, each from 2.75 x the freezing temperature down by a factor of 2.5 with 6000 moves
// per agent, and keeps a window only if it improves. A window is an instance of its own: its agents
// are renumbered by position, position limits are shifted, and the sentinel row and column hold the
// arcs to the two agents next to the window. Cost deltas inside it do not depend on the rest of the
// order. The refined order replaces the incumbent only through promote (full verification).
// AN_NOREFINE=1 turns it off.
static auto glob() { return tie(N, O, W, Sm, Rm, lo0, hi0, lo, hi, edges, succs, anc, desc_); }
template <class... A> tuple<A...> valT(tuple<A&...>);
typedef decltype(valT(glob())) Inst;
static void swapInst(Inst& I) {
    apply([](auto&... x) { auto g = tie(x...); glob().swap(g); }, I);
    dualU.clear(); rkN = 0; nbTick = 0;
}
// Replaces the globals (kept in F) by the instance of the window [l, l + n) of order P.
static void loadWindow(Inst& F, const vector<int>& P, int l, int n) {
    F = Inst(); auto& [m, o, w, s, r, a0, b0, a1, b1, ed, su, an, de] = F;
    m = n; s.resize(n * n); r = s; su.resize(n); an.resize(n); de = an;
    vector<unsigned> z(2 * n);   // arcs over the two borders
    auto arc = [](int u, int v) { return (unsigned)Sm[u * N + v] << 13 | (unsigned)Rm[u * N + v]; };
    WKC(0, n * n);
    for (int i = 0; i < n; i++) {
        int a = P[l + i]; o.push_back(O[a]); w.push_back(W[a]);
        a0.push_back(max(1, lo0[a] - l)); b0.push_back(min(n, hi0[a] - l));
        if (l) z[i] = arc(P[l - 1], a);
        if (l + n < N) z[n + i] = arc(a, P[l + n]);
        for (int j = 0; j < n; j++) {
            int b = P[l + j]; s[i * n + j] = Sm[a * N + b]; r[i * n + j] = Rm[a * N + b];
            if (desc_[a][b]) su[i].push_back(j), de[i][j] = an[j][i] = 1;
        }
    }
    a1 = a0; b1 = b0;
    swapInst(F); buildNeighbours();
    for (int i = 0; i < n; i++) SRm[n * (n + 1) + i] = z[i], SRm[i * (n + 1) + n] = z[n + i];
}
static void refine(double tEnd, double Tf) {
    vector<int> P = bestOrd; Eval e = evaluate(P); State cur; Inst F;
    int n = min(60, N), at = irand(N);
    const double tb = elapsed(); Hest = max(1.0, (double)(Qsum + e.G));
    buildNeighbours(); tEnd -= 1.5 * (elapsed() - tb);   // the full instance is rebuilt before returning
    while (elapsed() < tEnd) {
        int l = min(max(0, at), N - n);
        at += n / 2; if (at >= N - n / 4) at = -irand(n / 2 + 1);
        Hest = max(1.0, (double)(Qsum + e.G));
        loadWindow(F, P, l, n);
        vector<int> id(n), p2(P.begin() + l, P.begin() + l + n); iota(id.begin(), id.end(), 0);
        cur.init(id); cur.C = e.cost; cur.G = e.G; cur.E = e.E;
        double T = Tf * 2.75, val = 0, top = 0, iH = 1 / Hest; int k = 6000 * n; const double rat = pow(2.5, -64.0 / k);
        for (; k > 0; k--) {
            if ((k & 63) == 0) { T *= rat; if ((k & 511) == 0 && elapsed() > tEnd) break; }
            ITER++; ull r = rng(), q = rng(); int op = pickOp(r); Mv mv; ST.att[op]++;
            double thr = -T * expVar(q);
            if (!propose(cur, op, mv, r, q, {thr, iH, 1.0 / (double)B, B - cur.C, true})) continue;
            double d = deltaLog(cur.G, mv.dG, mv.dC, mv.dE);
            if (!(d > thr)) continue;
            applyMove(cur, mv); val += d; ST.imp[op] += d > 0;
            iH = 1 / max(1.0, (double)(Qsum + cur.G));
            if (val > top + 1e-12) { top = val; id = cur.ord(); e.cost = cur.C; e.G = cur.G; e.E = cur.E; }
        }
        for (int i = 0; i < n; i++) P[l + i] = p2[id[i]];
        swapInst(F);
    }
    buildNeighbours();
    cur.init(P); promote(cur);
}
// How strongly cost ties agents to their place: mean over agents of the cost change of a move by N/8
// positions, in units of the objective worth of one arc of full gain, clipped at 1. A window holds
// the useful partners of its agents only when this is not negligible (from 0.08 on).
static bool local(const State& s) {
    const int D = max(1, N / 8), *PO = s.po + PAD, *PW = s.pw + PAD; double z = 0;
    for (int p = 0; p + D < N; p++) for (int x : {s.ob[PAD + p], s.ob[PAD + p + D]})
        z += min(1.0, 1.0 / (double)B * ((double)Qsum + 1e5 * (N - 1)) / 1e5 * fabs((double)W[x] * (PO[p + D] - PO[p]) - (double)O[x] * (PW[p + D] - PW[p])));
    return z >= 0.16 * (N - D);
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
// Cost weight for binding budgets. At a hard wall C <= B the walk keeps only a slack of about
// T / w, w = the marginal value of cost there (measured 10 to 100 times the weight 1 of the
// objective), so most acceptable moves are blocked. The walk therefore carries cost weight cw / B
// itself (cwX = (cw - 1) / B), adjusted at every clock check from T and the slack alone so that the
// slack stays near CW_M * T / cw. A loose budget keeps cw at 1, the plain objective. It starts
// when T has fallen to CW_TR of its start value: a walk that touches the budget only while hot is better left alone.
// AN_NOCW=1: off.
static const double CW_M = 5, CW_ETA = 0.002, CW_MAX = 200, CW_TR = 0.25;
static int driftOn = -1; static double driftD = 0;  // diagnostics: -1 no probe, 0 off, 1 on
// Chained exchanges from the incumbent, as in Lin-Kernighan: each step makes the best exchange at the
// ends of the arcs just cut, without restoring a cut arc, even if the order gets worse; the chain is
// kept as soon as it beats the incumbent. Used for the last CHAIN_FR of the walk's time.
static double chainFr = 0.085;       // AN_CHAIN
static ll nChain = 0, nChainOk = 0;
static void chainPolish(double end) {
    State root, s; root.init(bestOrd);
    while (elapsed() < end) {
        Mv m; ull r = rng();
        WKC(16, 20);
        if (!proposeRecon(root, m, r | 1023ull << 43, Filt())) continue;   // never a cross exchange
        s = root; nChain++;
        int ban[32], nb = 0;
        for (int depth = 0; depth < 9; depth++) {
            int cut[3] = {m.t, m.a, m.a + m.len}; const short* o = s.ob + PAD;
            for (int i : cut) ban[nb++] = o[i - 1] * 512 + o[i];
            applyMove(s, m);
            if (better(keyOf(s.G, s.C, s.E), bestKey) && promote(s)) { root = s; nChainOk++; break; }
            if (elapsed() >= end) return;
            double best = -INFINITY; Mv v;
            auto banned = [&](int a, int b) { return find(ban, ban + nb, a * 512 + b) != ban + nb; };
            auto tryArc = [&](int x, int y) {
                if (banned(x, y) || !bestExchange(s, s.pos[x], s.pos[y], v, Filt(), false)) return;
                int j = v.t, k = v.a, l = k + v.len;
                if (banned(o[j - 1], o[k]) || banned(o[l - 1], o[j]) || banned(o[k - 1], o[l])) return;
                double d = deltaLog(s.G, v.dG, v.dC, v.dE);
                if (d > best) best = d, m = v;
            };
            for (int i : {cut[0], cut[0] + m.len, cut[2]}) {
                if (i > 0) { const Nb& l = nbL[1][o[i - 1]]; for (int q = 0; q < l.n; q++) tryArc(o[i - 1], l.v[q]); }
                if (i < N) { const Nb& l = nbL[0][o[i]]; for (int q = 0; q < l.n; q++) tryArc(l.v[q], o[i]); }
            }
            if (best == -INFINITY) break;
        }
    }
}
// Acceptance-driven cooling. A 4.4 s run keeps up with a 120 s run while more than about 12 % of the
// proposals are accepted and finds almost nothing once fewer than about 0.1 % are, but the
// temperatures of these two points differ by a factor of up to 10 between inputs. So after the drift
// probe T falls only as far as needed for the measured acceptance to follow a log-linear path in
// time from acHi (or the acceptance measured there, if lower) to acLo; the last acQ of the time is a
// geometric quench. T never rises. The measure is accepted moves per proposal, as the geometric mean
// over all moves and over moves that change the gain: with sparse gains most moves do not, and stay
// accepted long after the gain has frozen. AN_ACC=0 restores the fixed geometric schedule;
// AN_ACC=<hi>/<lo>/<q> is a test knob.
static double acHi = 0.12, acLo = 0.001, acQ = 0.06; static bool acOn = true;
static void runSA(State cur, double tEnd, double t1frac) {
    const double tAll = tEnd;
    if (const char* e = getenv("AN_CHAIN")) chainFr = atof(e);
    if (rcnOn) tEnd -= max(0.0, tEnd - elapsed()) * chainFr;
    saEnd = tEnd;
    // calibration: sample strictly worsening, legal, budget-feasible, finite moves
    vector<double> w;
    for (int it = 0; it < 4000 && (int)w.size() < 400; it++) {
        Mv mv; ull r = rng(), q = rng(); int op = pickOp(r);
        if (!prop(cur, op, mv, r, q) || !movFeasible(cur, mv)) continue;
        double d = deltaLog(cur.G, mv.dG, mv.dC, mv.dE);
        if (d < 0 && isfinite(d)) w.push_back(-d);
    }
    nWorseSamples = w.size();
    if (w.size() < 30) { saFallback = 1; runPD(cur, tAll); return; }
    nth_element(w.begin(), w.begin() + w.size() / 2, w.end());
    double m = w[w.size() / 2];
    if (!(m > 0)) { saFallback = 1; runPD(cur, tAll); return; }
    T0g = m / log(2.0); T1g = T0g * t1frac;
    double t0 = elapsed(), T = T0g, lam = 0, cw = 1, lx = 0, dSum = 0; ll dN = 0; const ll c0 = cur.C;
    bool probe = !envFlag("ANNEAL_NODRIFT"), rf = false, cwOn = !envFlag("AN_NOCW");
    double fSum = 0; ll fN = 0; vector<double> fM;   // mean objective of the walk per 2 % of the time
    if (const char* e = getenv("AN_ACC")) acOn = sscanf(e, "%lf/%lf/%lf", &acHi, &acLo, &acQ) == 3;
    ll nA = 0, nG = 0, p0 = 0; bool useG = true;   // accepted moves, those with dG != 0, proposals at the window start
    const double lt1 = log(t1frac); double wt = 0, lt = 0, la0 = 1, tq = 0, ltq = 0;   // lt = ln(T / T0g)
    const bool acRf = envFlag("AN_ACRF");   // cool by acceptance also where the refinement follows
    promote(cur);
    const double iB = 1.0 / (double)B; double iH = Qsum + cur.G > 0 ? 1.0 / (double)(Qsum + cur.G) : 1e300, iHb = 0;
    ll Hb = 0, Cb = 0, Eb = 0;
    auto setBest = [&] { Hb = Qsum + cur.G; Cb = cur.C; Eb = cur.E; iHb = Hb > 0 ? 1.0 / (double)Hb : 0; };
    setBest();
    while (true) {
        if ((++ITER & 511) == 0) {
            double now = elapsed();
            if (now > tEnd) break;
            double fr = (now - t0) / max(1e-9, tEnd - t0);
            if (rf) {   // frozen when the mean stops rising
                fSum += keyOf(cur.G, cur.C, cur.E).v; fN++;
                if (fr * 50 >= (double)fM.size() + 1) {
                    fM.push_back(fSum / (double)fN); fSum = 0; fN = 0; size_t k = fM.size();
                    if (k > 16 && fM[k - 1] + fM[k - 2] - fM[k - 5] - fM[k - 6] < 0.016) { cwX = 0; refine(tEnd, T); break; }
                }
            }
            if (!acOn || fr < DRIFT_FP || (rf && !acRf)) {
                T = T0g * pow(T1g / T0g, fr);
                if (fr < 0.5 * DRIFT_FP) nA = nG = 0, p0 = ITER;
            } else {
                if (fr >= 1 - acQ) {   // quench
                    if (tq == 0) tq = fr, ltq = lt;
                    lt = ltq + min(0.0, lt1 - ltq) * (fr - tq) / (1 - tq);
                } else if (fr >= wt + 0.0025 && (nA >= 30 || fr >= wt + 0.02)) {
                    if (la0 > 0) useG = nG >= 30;
                    double la = 0.5 * log((nA + 0.5) * ((useG ? nG : nA) + 0.5)) - log(ITER - p0 + 1.0);
                    if (la0 > 0) la0 = min(la, log(acHi)), lt = DRIFT_FP * lt1;
                    double tgt = la0 + (min(log(acLo), la0 - 4) - la0) * (fr - DRIFT_FP) / (1 - acQ - DRIFT_FP);
                    lt = max(1.5 * lt1, lt - min(0.15, max(0.0, 0.5 * (la - tgt))));
                    nA = nG = 0; p0 = ITER; wt = fr;
                }
                T = T0g * exp(lt);
                fr = max(DRIFT_FP, lt / lt1);   // the drift weight below follows the temperature
            }
            if (probe) {
                if (fr >= DRIFT_FP) {
                    rf = !envFlag("AN_NOREFINE") && local(cur);
                    probe = false; driftD = dN ? dSum / dN : 0.0; driftOn = driftD >= DRIFT_TH;
                } else if (fr >= 0.5 * DRIFT_FP) { dSum += (double)(cur.C - c0) / (double)B; dN++; }
            }
            lam = driftOn == 1 && fr < DRIFT_END ? (DRIFT_M0 - 1) * (1 - fr / DRIFT_END) / (double)B : 0.0;
            if (cwOn && T < CW_TR * T0g) cw = min(CW_MAX, max(1.0, cw * (1 + CW_ETA * max(-1.0, 1 - (double)(B - cur.C) * iB * cw / (CW_M * T))))), cwX = (cw - 1) * iB;
            lx = lam + cwX;
        }
        ull r = rng(), q = rng(); int op = pickOp(r); Mv mv; ST.att[op]++;
        double thr = -T * expVar(q);
        if (!propose(cur, op, mv, r, q, {thr, iH, iB + lx, B - cur.C, lam == 0})) continue;
        ST.leg[op]++;
        // da = log1p(x) + y is compared with the threshold through x - x^2 <= log1p(x) <= x (x > -0.5);
        // the exact value is only needed between the bounds
        double x = (double)mv.dG * iH, up = x - (iB + lx) * (double)mv.dC - 2e-6 * (double)mv.dE;
        if (up <= thr) continue;
        if (!(x > -0.5 && up - x * x > thr) && !(deltaLog(cur.G, mv.dG, mv.dC, mv.dE) - lx * (double)mv.dC > thr)) continue;
        up += lx * (double)mv.dC;
        bool imp = up > 0 && ((x > -0.5 && up - x * x > 0) || deltaLog(cur.G, mv.dG, mv.dC, mv.dE) > 0);
        applyMove(cur, mv); ST.acc[op]++;
        nA++, nG += mv.dG != 0;
        ll H = Qsum + cur.G; iH = H > 0 ? 1.0 / (double)H : 1e300;
        if (imp) {
            ST.imp[op]++;
            // log H <= log Hb + (H - Hb) / Hb: skip the exact key when even this is below the incumbent
            if (Hb > 0 && (double)(H - Hb) * iHb - (double)(cur.C - Cb) * iB - 2e-6 * (double)(cur.E - Eb) < -1e-12) continue;
            if (better(keyOf(cur.G, cur.C, cur.E), bestKey) && promote(cur)) setBest();
        }
    }
    if (envFlag("MERGED_LOG")) fprintf(stderr, "ANNEAL drift D=%.4f on=%d lists=%d assignment max %.4f s cw=%.2f\n", driftD, driftOn, rkN, apMax, cw);
    cwX = 0;
    double before = bestKey.v;
    if (rcnOn && chainFr > 0) chainPolish(tAll);
    if (envFlag("MERGED_LOG")) fprintf(stderr, "CHAIN tries=%lld wins=%lld log_delta=%.6f\n", nChain, nChainOk, bestKey.v - before);
    tEnd = tAll;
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
        bool lg = prop(s, op, mv);
        if (mv.type < 0) continue;
        if (mv.type == 0 && (mv.t == mv.a || mv.t < 0 || mv.t + mv.len > N || mv.a < 0 || mv.a + mv.len > N)) continue;
        if (mv.type == 1 && (mv.t < mv.a + 2 || mv.t >= N)) continue;
        if (mv.type == 2 && (mv.len < 2 || mv.t < 0 || mv.t + mv.len > N || mv.a < 0 || mv.a + mv.len > N)) continue;
        vector<int> o2 = s.ord(); applyRaw(o2, mv);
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
        vector<int> o2 = s.ord(); applyRaw(o2, m);
        Eval e = evaluate(o2);
        nCmp++; nCmpLegal += e.structOk;
        return lg == e.structOk && (!lg || (e.cost == s.C + m.dC && e.G == s.G + m.dG && e.E == s.E + m.dE));
    };
    for (int it = 0; it < 100000 && N >= 3; it++) {
        int len = 1 + irand(min(MAXL, N - 1)), a = irand(N - len + 1), t = irand(N - len + 1), kind = it % 3;
        Mv m; bool lg;
        if (kind == 0) { if (t == a) continue; lg = evalBlock(s, a, len, t, m); }
        else if (kind == 1) { int j = irand(N); if (j < a + 2) continue; lg = evalSwap(s, a, j, m); }
        else { if (len < 2 || (t != a && abs(t - a) > room<false>(s, a, len, t < a))) continue; lg = evalRev(s, a, len, t, m); }
        if (!check(lg, m)) { if (badCmp < 5) fprintf(stderr, "FAST-MISMATCH kind=%d a=%d len=%d t=%d legal=%d\n", kind, a, len, t, lg); badCmp++; }
        if (it % 199 == 0) {
            int L = a - room<false>(s, a, len, 1), R = a + room<false>(s, a, len, 0);
            for (int u = 0; u + len <= N; u++) if (u != a) {
                Mv m3; m3.type = 0; m3.a = a; m3.len = len; m3.t = u;
                vector<int> o2 = s.ord(); applyRaw(o2, m3);
                if (evaluate(o2).structOk != (u >= L && u <= R)) { if (badRange < 5) fprintf(stderr, "RANGE-MISMATCH a=%d len=%d t=%d L=%d R=%d\n", a, len, u, L, R); badRange++; }
            }
        }
        Mv mv;
        if (prop(s, irand(OP_N), mv)) applyMove(s, mv);
        if (it % 1000 == 0) {
            State f; f.init(s.ord());
            f.pos[N] = s.pos[N]; if (memcmp(&f, &s, sizeof f)) badState++;
        }
    }
    fprintf(stderr, "selftest-fast N=%d checked=%lld (legal %lld) mismatch=%lld range_mismatch=%lld state_mismatch=%lld\n", N, nCmp, nCmpLegal, badCmp, badRange, badState);
    // rcn: the candidate third cuts of reconCands against every exchange within the caps (full
    // evaluator), then the chosen move's deltas, including endpoint cuts and adjacent segments
    ll rTot = 0, rMiss = 0, rFalse = 0, rDelta = 0, rMoves = 0, B0 = B;
    for (int it = 0; it < 20000 && N >= 3; it++) {
        B = max(B0, s.C);   // the start order may be over budget; rcn only proposes C <= B
        int x = irand(N), y = irand(N);
        if (it % 4 == 0) { x = s.ob[PAD + irand(N)]; y = s.ob[PAD + min(N - 1, s.pos[x] + 2 + irand(4))]; }
        if (it % 4 == 1) { y = s.ob[PAD + irand(N)]; x = s.ob[PAD + min(N - 1, s.pos[y] + irand(3 * RCAP))]; }
        int px = s.pos[x], py = s.pos[y];
        if (x == y || py == px + 1) continue;
        vector<Tri> got, brute; reconCands(s, px, py, [&](int a, int m, int e) { got.push_back({a, m, e}); });
        auto legal = [&](int a, int m, int e) { vector<int> o2 = s.ord(); rotate(o2.begin() + a, o2.begin() + m, o2.begin() + e); return evaluate(o2).structOk; };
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
        for (auto& t : G) if (!Bt.count(t)) { if (rFalse < 3) { vector<int> o2 = s.ord(); rotate(o2.begin() + get<0>(t), o2.begin() + get<1>(t), o2.begin() + get<2>(t)); fprintf(stderr, "RCN-FALSE px=%d py=%d a=%d m=%d e=%d why=%s\n", px, py, get<0>(t), get<1>(t), get<2>(t), evaluate(o2).why); } rFalse++; }
        Mv m;
        if (prop(s, OP_RCN, m)) {
            vector<int> o2 = s.ord(); applyRaw(o2, m);
            Eval e = evaluate(o2); rMoves++;
            if (!e.structOk || e.cost != s.C + m.dC || e.G != s.G + m.dG || e.E != s.E + m.dE || e.cost > B) rDelta++;
            else if (urand() < 0.3) applyMove(s, m);
        }
        if (prop(s, irand(OP_N), m)) applyMove(s, m);
    }
    B = B0;
    { State f; f.init(s.ord()); f.pos[N] = s.pos[N]; if (memcmp(&f, &s, sizeof f)) badState++; }
    fprintf(stderr, "selftest-rcn N=%d cands=%lld missing=%lld false_legal=%lld moves=%lld move_mismatch=%lld state_mismatch=%lld\n", N, rTot, rMiss, rFalse, rMoves, rDelta, badState);
    // refinement windows: legality and deltas of every proposal inside a loaded window against the full
    // evaluator on the spliced order, the state after the moves, and the restored full instance
    ll wMoves = 0, wBad = 0, wState = 0, wRest = 0;
    vector<unsigned> sr0(SRm, SRm + (N + 1) * (N + 1)); const ll Bs = B;
    for (int it = 0; it < 300 && N >= 3; it++) {
        vector<int> P = s.ord(); int n = min(N, 3 + irand(it % 4 ? 60 : 8)), l = irand(N - n + 1), full = N;
        Eval e = evaluate(P); B = max(Bs, e.cost); Inst F; loadWindow(F, P, l, n);
        vector<int> id(n); iota(id.begin(), id.end(), 0);
        State c; c.init(id); c.C = e.cost; c.G = e.G; c.E = e.E;
        for (int z = 0; z < 100; z++) {
            Mv m; bool lg = prop(c, irand(OP_N), m); if (!lg) continue;
            State c0 = c; applyMove(c, m); vector<int> Q = P; for (int i = 0; i < n; i++) Q[l + i] = P[l + c.ob[PAD + i]];
            swapInst(F); Eval f = evaluate(Q); swapInst(F);
            wMoves++; wBad += !f.structOk || f.cost != c.C || f.G != c.G || f.E != c.E;
            if (irand(3) == 0) c = c0;
        }
        State d; d.init(c.ord()); d.C = c.C; d.G = c.G; d.E = c.E;
        for (int i = 0; i < n; i++) wState += d.ab[PAD] != c.ab[PAD] || d.ob[PAD + i] != c.ob[PAD + i] || d.pos[i] != c.pos[i] || d.ab[PAD + i + 1] != c.ab[PAD + i + 1] || d.po[PAD + i + 1] != c.po[PAD + i + 1] || d.pw[PAD + i + 1] != c.pw[PAD + i + 1];
        vector<int> Q = P; for (int i = 0; i < n; i++) Q[l + i] = P[l + c.ob[PAD + i]];
        swapInst(F); buildNeighbours(); wRest += N != full || !equal(sr0.begin(), sr0.end(), SRm);
        if (evaluate(Q).structOk) s.init(Q);
    }
    B = Bs;
    fprintf(stderr, "selftest-win N=%d moves=%lld move_mismatch=%lld state_mismatch=%lld restore_mismatch=%lld\n", N, wMoves, wBad, wState, wRest);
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
    rng.seed(seed); for (int i = 0; i < 258; i++) lnTab[i] = -log(1 - i / 512.0);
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
    reconInit(); buildOpTab();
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
    if (!haveStart) { res.ord = cheapest.ord(); return res; }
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
