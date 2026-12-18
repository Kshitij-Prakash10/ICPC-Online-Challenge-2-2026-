// Multi-Agent Collaboration Routing -- budget-feasibility-focused solver (Agent 1).
// C++17, one instance on stdin, N space-separated 1-based IDs on stdout.
//
// Pipeline:
//   1. parse (fixed-point thousandths for Q,S,R; int64 cost data)
//   2. precedence closure + window tightening; EDF structural baseline
//   3. Smith order check, bound-guided greedy construction (admissible pair bound)
//   4. if still over budget: cost repair (block insertion descent + window DP),
//      escalating beam over prefixes (bound pruning, same-set dominance), cost ILS
//   5. once feasible: simulated annealing on the exact log-score under the hard budget
//   6. print the best fully re-verified budget-feasible order (else cheapest structural)
//
// Environment overrides (testing only; defaults are the contest settings):
//   SB_TIME=<seconds>   search cutoff (default 4.4)
//   SB_MODE=edf|greedy|full  feasibility phase portfolio (default full)
//   SB_NOIMPROVE=1      stop after the feasibility phase (no score SA)
//   SB_SEED=<int>       RNG seed
//   SB_LOG=1            one summary line on stderr
//   SB_SELFTEST=1       (N<=8) exhaustive checks of EDF, bound and slack filter on stderr
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
typedef unsigned long long ull;
typedef bitset<512> BS;

static chrono::steady_clock::time_point T0;
static inline double elapsed() {
    return chrono::duration<double>(chrono::steady_clock::now() - T0).count();
}

// ---------------------------------------------------------------- input
static vector<char> buf;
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
static double edfT = -1; static ll edfCost = -1;
static bool tryOrder(const vector<int>& p, const char* src) {
    Eval e = evaluate(p);
    if (!e.structural) return false;
    if (!cheapest.has || e.C < cheapest.C) { cheapest.has = true; cheapest.p = p; cheapest.C = e.C; cheapest.G = e.G; cheapest.E = e.E; }
    if (e.C > Bud) return false;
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

// Closure-ratio (Sidney-style) greedy: repeatedly pick the unplaced agent v whose unplaced
// ancestor closure A(v), greedily extended by successors that lower the ratio, has the
// smallest O(A)/W(A); schedule A first (Smith order inside), guarded by the slack filter,
// the admissible bound and the EDF prefix oracle.
static bool closureGreedy(bool prune, vector<int>& out, double noise) {
    vector<int> seq; seq.reserve(N);
    BS placed, target;
    vector<ll> rd = rowDiff0;
    ll L = rootL;
    vector<int> cnt;
    vector<pair<ll,int>> cand;
    vector<int> ext;
    uniform_real_distribution<double> U(1.0 - noise, 1.0 + noise);
    for (int k = 0; k < N; ++k) {
        int dstar = slackFilter(placed, k, cnt);
        if (dstar < 0) return false;
        if ((target & ~placed).none()) {
            BS unpl = ~placed;
            ll bo = -1, bw = 1; BS bestA;
            for (int v = 0; v < N; ++v) {
                if (placed[v]) continue;
                BS A = anc[v] & unpl; A[v] = 1;
                ll ao = 0, aw = 0;
                for (int y = A._Find_first(); y < N; y = A._Find_next(y)) { ao += O[y]; aw += W[y]; }
                // extend by agents that become ready after A and lower the ratio
                ext.clear();
                for (int y = A._Find_first(); y < N; y = A._Find_next(y))
                    for (int c : succ[y])
                        if (!placed[c] && !A[c] && (anc[c] & unpl & ~A).none()) ext.push_back(c);
                sort(ext.begin(), ext.end());
                ext.erase(unique(ext.begin(), ext.end()), ext.end());
                sort(ext.begin(), ext.end(), smithLess);
                for (int y : ext) if (O[y] * aw < ao * W[y]) { A[y] = 1; ao += O[y]; aw += W[y]; }
                if (noise > 0) ao = (ll)(ao * U(rng));
                if (bo < 0 || (__int128)ao * bw < (__int128)bo * aw) { bo = ao; bw = aw; bestA = A; }
            }
            target = bestA;
        }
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
    for (int b = a + 1, d = 1; b < N && d <= maxDist; ++b, ++d) {
        int y = s.p[b];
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
    vector<ll> Dp(F, LLONG_MAX), osum(F, 0);
    vector<signed char> par(F, -1);
    for (int m = 1; m < F; ++m) { int lb = __builtin_ctz(m); osum[m] = osum[m & (m - 1)] + O[A[lb]]; }
    Dp[0] = 0;
    for (int m = 0; m < F; ++m) {
        if (Dp[m] == LLONG_MAX) continue;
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
    vector<ll> Dp(F, LLONG_MAX), osum(F, 0);
    vector<signed char> par(F, -1);
    for (int m = 1; m < F; ++m) { int lb = __builtin_ctz(m); osum[m] = osum[m & (m - 1)] + O[A[lb]]; }
    Dp[0] = 0;
    for (int m = 0; m < F; ++m) {
        if (Dp[m] == LLONG_MAX) continue;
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

static void costRepair(Sol& s, double deadline) {
    for (int round = 0; round < 50 && elapsed() < deadline; ++round) {
        bool imp = costDescent(s, deadline);
        int b = N <= 12 ? N : 12;
        for (int st = 0; st + 1 < N && elapsed() < deadline; st += max(1, b / 2))
            if (windowDP(s, st, b)) imp = true;
        if (s.C > Bud) {
            int K = min(N, 13), fails = 0;
            for (int t = 0; t < 4 * N && fails < 2 * N && s.C > Bud && elapsed() < deadline; ++t) {
                if (randomSlotDP(s, K)) { imp = true; fails = 0; } else ++fails;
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

// ---------------------------------------------------------------- beam over prefixes
struct BState { vector<int> seq; BS placed; vector<ll> rd; ll L; ull h; };
static vector<ull> zob;
static bool beamSearch(int width, double deadline, int perState) {
    vector<BState> cur(1);
    cur[0].placed.reset(); cur[0].rd = rowDiff0; cur[0].L = rootL; cur[0].h = 0;
    vector<int> cnt;
    struct Child { ll L; int hiv; int par; int x; ull h; bool needCheck; };
    vector<Child> pool;
    for (int k = 0; k < N; ++k) {
        if (elapsed() > deadline) return false;
        pool.clear();
        for (int si = 0; si < (int)cur.size(); ++si) {
            BState& st = cur[si];
            int dstar = slackFilter(st.placed, k, cnt);
            if (dstar < 0) continue;
            vector<Child> ch;
            int minHi = INT_MAX;
            for (int x = 0; x < N; ++x) {
                if (st.placed[x] || lo[x] > k) continue;
                if ((anc[x] & st.placed) != anc[x]) continue;
                minHi = min(minHi, hi[x]);
            }
            for (int x = 0; x < N; ++x) {
                if (st.placed[x] || lo[x] > k || hi[x] > dstar) continue;
                if ((anc[x] & st.placed) != anc[x]) continue;
                ll nl = st.L + st.rd[x];
                if (nl > Bud) continue;
                ch.push_back({nl, hi[x], si, x, st.h ^ zob[x], hi[x] != minHi});
            }
            int keep = min((int)ch.size(), perState);
            partial_sort(ch.begin(), ch.begin() + keep, ch.end(), [](const Child& a, const Child& b) {
                if (a.L != b.L) return a.L < b.L;
                return a.hiv < b.hiv;
            });
            for (int t = 0; t < keep; ++t) pool.push_back(ch[t]);
        }
        if (pool.empty()) return false;
        sort(pool.begin(), pool.end(), [](const Child& a, const Child& b) {
            if (a.L != b.L) return a.L < b.L;
            if (a.hiv != b.hiv) return a.hiv < b.hiv;
            return a.x < b.x;
        });
        vector<BState> nxt;
        unordered_set<ull> seen;
        for (auto& c : pool) {
            if ((int)nxt.size() >= width) break;
            if (seen.count(c.h)) continue;  // same executed set, lower L kept (cost dominance)
            BState ns;
            ns.seq = cur[c.par].seq; ns.seq.push_back(c.x);
            if (c.needCheck && !edfComplete(ns.seq, nullptr, 0)) continue;
            seen.insert(c.h);
            ns.placed = cur[c.par].placed; ns.placed[c.x] = 1;
            ns.rd = cur[c.par].rd; ns.L = c.L; ns.h = c.h;
            for (int y = 0; y < N; ++y) if (!ns.placed[y]) ns.rd[y] -= D[(size_t)y * N + c.x];
            nxt.push_back(std::move(ns));
        }
        if (nxt.empty()) return false;
        cur.swap(nxt);
        // EDF(Smith-tie) completion of the most promising prefix every few levels
        if (k % max(1, N / 16) == 0 && k + 1 < N) {
            vector<int> full;
            if (edfComplete(cur[0].seq, &full, 1)) tryOrder(full, "beam-edf-completion");
            if (best.has) return true;
        }
    }
    for (auto& st : cur) tryOrder(st.seq, "beam");
    return best.has;
}

// ---------------------------------------------------------------- score improvement (SA)
static void improve(double deadline) {
    if (!best.has || N < 2) return;
    Sol s; s.load(best.p);
    auto curKey = [&]() { return scoreKey(s.G, s.C, s.E); };
    pair<int,double> bestKey = scoreKey(best.G, best.C, best.E);
    auto propose = [&](int& fi, int& fj, int& fk, ll& dC, ll& dG, ll& dE) -> bool {
        if (rng() % 4 == 0) {  // non-adjacent exchange; encoded with fk = -1
            int a = (int)(rng() % (N - 1));
            int maxd = (rng() % 2) ? 1 + (int)(rng() % 8) : 1 + (int)(rng() % N);
            int cnt = 0; fi = -1;
            sweepSwap(s, a, maxd, [&](int, int b, ll c) {  // reservoir-sample one legal partner
                if (rng() % (++cnt) == 0) { fi = a; fj = b; dC = c; }
                return true;
            });
            if (fi < 0 || s.C + dC > Bud) return false;
            fk = -1;
            swapEdgeDelta(s, fi, fj, dG, dE);
            return true;
        }
        int L = 1 + (int)(rng() % 3);
        if (L > N - 1) L = N - 1;
        int a = (int)(rng() % (N - L + 1));
        int dir = (rng() & 1) ? 1 : -1;
        int maxd = (rng() % 4) ? 1 + (int)(rng() % 8) : 1 + (int)(rng() % N);
        fi = -1;
        sweepBlock(s, a, L, maxd, dir, [&](int i, int j, int k, ll c) { fi = i; fj = j; fk = k; dC = c; return true; });
        if (fi < 0) return false;
        if (s.C + dC > Bud) return false;
        edgeDelta(s, fi, fj, fk, dG, dE);
        return true;
    };
    // temperature calibration
    vector<double> worse;
    for (int t = 0; t < 4000 && (int)worse.size() < 400; ++t) {
        int i, j, k; ll dC, dG, dE;
        if (!propose(i, j, k, dC, dG, dE)) continue;
        double d = scoreDelta(Qsum + s.G, dG, dC, dE);
        if (d < 0 && d > -1e17) worse.push_back(-d);
    }
    double T0v = 1e-4, T1v = 1e-6;
    if (worse.size() >= 20) {
        nth_element(worse.begin(), worse.begin() + worse.size() / 2, worse.end());
        double m = worse[worse.size() / 2];
        T0v = m / log(2.0); T1v = m / log(1000.0) * 0.05;
    }
    double start = elapsed(), span = max(1e-3, deadline - start);
    double T = T0v;
    long long it = 0;
    uniform_real_distribution<double> U01(0, 1);
    while (true) {
        if ((it & 255) == 0) {
            double now = elapsed();
            if (now >= deadline) break;
            double fr = (now - start) / span;
            T = T0v * pow(T1v / T0v, fr);
        }
        ++it;
        int i, j, k; ll dC, dG, dE;
        if (!propose(i, j, k, dC, dG, dE)) continue;
        double d = scoreDelta(Qsum + s.G, dG, dC, dE);
        if (d >= 0 || U01(rng) < exp(d / T)) {
            if (k < 0) applyExchange(s, i, j, dC, dG, dE); else applySwap(s, i, j, k, dC, dG, dE);
            if (curKey() > bestKey) {
                if (tryOrder(s.p, "sa")) bestKey = scoreKey(best.G, best.C, best.E);
                else s.load(s.p);  // resync (should not happen)
            }
        }
    }
}

// ---------------------------------------------------------------- self test (N<=8)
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
int main() {
    T0 = chrono::steady_clock::now();
    {
        const size_t CH = 1 << 20; size_t got;
        vector<char> tmp(CH);
        while ((got = fread(tmp.data(), 1, CH, stdin)) > 0) buf.insert(buf.end(), tmp.begin(), tmp.begin() + got);
    }
    double cutoff = 4.4;
    if (const char* e = getenv("SB_TIME")) cutoff = atof(e);
    string mode = "full";
    if (const char* e = getenv("SB_MODE")) mode = e;
    bool noImprove = getenv("SB_NOIMPROVE") != nullptr;
    if (const char* e = getenv("SB_SEED")) rng.seed(strtoull(e, nullptr, 10));
    bool log_ = getenv("SB_LOG") != nullptr;

    N = (int)readInt(); L0 = readInt(); Bud = readInt();
    if (N <= 0) { printf("\n"); return 0; }
    Qt.resize(N); O.resize(N); W.resize(N); PO.resize(N);
    for (int i = 0; i < N; ++i) { Qt[i] = readFixed(); O[i] = readInt(); W[i] = readInt(); PO[i] = readInt(); Qsum += Qt[i]; }
    Sm.assign((size_t)N * N, 0); Rm.assign((size_t)N * N, 0);
    for (size_t t = 0; t < (size_t)N * N; ++t) Sm[t] = (int)readFixed();
    for (size_t t = 0; t < (size_t)N * N; ++t) Rm[t] = (int)readFixed();
    M = (int)readInt();
    edges.resize(M);
    for (auto& e : edges) { e.first = (int)readInt() - 1; e.second = (int)readInt() - 1; }
    lo0.resize(N); hi0.resize(N);
    for (int i = 0; i < N; ++i) { lo0[i] = (int)readInt() - 1; hi0[i] = (int)readInt() - 1; }
    double parseT = elapsed();

    if (N == 1) { printf("1\n"); if (log_) fprintf(stderr, "SB n=1 trivial\n"); return 0; }

    bool structOk = buildStructure();
    if (!structOk) {  // malformed instance: print identity
        for (int i = 0; i < N; ++i) printf("%d%c", i + 1, i + 1 < N ? ' ' : '\n');
        if (log_) fprintf(stderr, "SB structure_infeasible\n");
        return 0;
    }
    smithRank.assign(N, 0);
    {
        vector<int> ord(N); iota(ord.begin(), ord.end(), 0);
        sort(ord.begin(), ord.end(), smithLess);
        for (int r = 0; r < N; ++r) smithRank[ord[r]] = r;
        tryOrder(ord, "smith");  // unconstrained Smith order (valid only if structurally legal)
    }
    zob.resize(N);
    for (auto& z : zob) z = rng();
    buildBound();
    if (getenv("SB_SELFTEST")) selfTest();

    if (N <= 9 && !getenv("SB_NOEXACT")) {  // tiny instance: exhaustive with bound pruning
        exactSmall();
        if (best.has) {
            string o; for (int k = 0; k < N; ++k) { o += to_string(best.p[k] + 1); o += (k + 1 < N ? ' ' : '\n'); }
            fwrite(o.data(), 1, o.size(), stdout);
            if (log_) fprintf(stderr, "SB mode=exact n=%d first_feasible_t=%.4f src=%s feasible=1 points=%.6f end=%.3f\n",
                              N, firstFeasibleT, firstFeasibleSrc.c_str(), pointsOf(best.G, best.C, best.E), elapsed());
            return 0;
        }
    }
    // 1. EDF baselines
    vector<int> edf;
    if (edfComplete({}, &edf, 0)) {
        Eval e = evaluate(edf);
        edfT = elapsed(); edfCost = e.structural ? e.C : -1;
        tryOrder(edf, "edf");
    }
    if (const char* e = getenv("SB_MOVETEST")) moveTest(atoi(e));
    if (mode == "costmin") {  // test-instance tool: minimise cost only for the whole time, print cheapest
        ll realB = Bud; Bud = 0;
        if (cheapest.has) { Sol s0; s0.load(cheapest.p); costRepair(s0, cutoff); }
        vector<int> cg;
        if (closureGreedy(false, cg, 0)) tryOrder(cg, "closure");
        for (int r = 0; cheapest.has && elapsed() < cutoff; ++r) {
            if (r % 50 == 0 && closureGreedy(false, cg, 0.2)) { Sol t; t.load(cg); costRepair(t, cutoff); }
            Sol t; t.load(cheapest.p);
            int kicks = 2 + (int)(rng() % 6);
            for (int q = 0; q < kicks; ++q) randomMove(t, 1 + (int)(rng() % max(1, N / 4)));
            costRepair(t, cutoff);
        }
        Bud = realB;
        string o; for (int k = 0; k < N; ++k) { o += to_string(cheapest.p[k] + 1); o += (k + 1 < N ? ' ' : '\n'); }
        fwrite(o.data(), 1, o.size(), stdout);
        if (log_) fprintf(stderr, "SB mode=costmin cheapest_struct=%lld budget=%lld\n", cheapest.C, Bud);
        return 0;
    }
    // Modes: edf (EDF only) | greedy (+ Smith-tie EDF, bound-guided greedy, noisy restarts)
    //        | beam (greedy + escalating beam) | repair (greedy + closure + repair/ILS) | full (all)
    bool useGreedy = mode != "edf";
    bool useClosure = mode == "full" || mode == "repair";
    bool useRepair = mode == "full" || mode == "repair";
    bool useBeam = mode == "full" || mode == "beam";
    vector<int> g;
    if (useGreedy) {
        vector<int> e2;
        if (edfComplete({}, &e2, 1)) tryOrder(e2, "edf-smith");
        if (greedyConstruct(0, true, g, 0)) tryOrder(g, "greedy");
        if (greedyConstruct(1, true, g, 0)) tryOrder(g, "greedy-score");
        if (!best.has && greedyConstruct(0, false, g, 0)) tryOrder(g, "greedy-noprune");
    }
    if (useRepair && !best.has && cheapest.has) { Sol s; s.load(cheapest.p); costRepair(s, cutoff); }
    if (useClosure && (!best.has || elapsed() < cutoff * 0.2)) {
        if (closureGreedy(true, g, 0)) tryOrder(g, "closure");
        else if (closureGreedy(false, g, 0)) tryOrder(g, "closure-noprune");
    }
    {
        int width = 8, ilsRound = 0, noiseRound = 0;
        while (!best.has && elapsed() < cutoff && cheapest.has) {
            bool did = false;
            if (useRepair) { Sol s; s.load(cheapest.p); costRepair(s, cutoff); did = true; if (best.has) break; }
            if (useBeam && width <= 4096) {
                // beam gets half the remaining time alone, but only a fifth when sharing with repair/ILS
                double frac = useRepair ? 0.2 : 0.5;
                double slice = min(cutoff, elapsed() + max(0.1, (cutoff - elapsed()) * frac));
                beamSearch(width, slice, 4);
                width *= 2; did = true;
                if (best.has) break;
            }
            if (useRepair) {  // cost ILS: kicks + repair on the cheapest structural order
                double sliceEnd = min(cutoff, elapsed() + 0.15);
                while (!best.has && elapsed() < sliceEnd) {
                    Sol t; t.load(cheapest.p);
                    int kicks = 2 + (int)(rng() % (3 + ilsRound % 6));
                    for (int q = 0; q < kicks; ++q) randomMove(t, 1 + (int)(rng() % max(1, N / 4)));
                    costRepair(t, sliceEnd);
                    ++ilsRound;
                }
            }
            if (mode == "greedy") {  // noisy restarts of the bound-guided greedy
                ++noiseRound;
                if (greedyConstruct(2, true, g, min(0.5, 0.02 * noiseRound))) tryOrder(g, "greedy-noise");
                did = true;
            }
            if (!did) break;
        }
    }
    double feasPhaseEnd = elapsed();
    if (!noImprove) improve(cutoff);

    // final output: re-verify
    const vector<int>* outp = nullptr;
    bool feasible = false;
    if (best.has) { Eval e = evaluate(best.p); if (e.structural && e.C <= Bud) { outp = &best.p; feasible = true; } }
    if (!outp && cheapest.has) outp = &cheapest.p;
    vector<int> ident;
    if (!outp) { ident.resize(N); iota(ident.begin(), ident.end(), 0); outp = &ident; }
    string s; s.reserve(N * 4);
    for (int k = 0; k < N; ++k) { s += to_string((*outp)[k] + 1); s += (k + 1 < N ? ' ' : '\n'); }
    fwrite(s.data(), 1, s.size(), stdout);
    fflush(stdout);
    if (log_) {
        fprintf(stderr, "SB mode=%s n=%d parse=%.3f edf_cost=%lld edf_t=%.4f first_feasible_t=%.4f src=%s feas_phase_end=%.3f feasible=%d cheapest_struct=%lld root_bound=%lld budget=%lld points=%.6f end=%.3f dp_bad=%lld\n",
                mode.c_str(), N, parseT, edfCost, edfT, firstFeasibleT, firstFeasibleSrc.c_str(), feasPhaseEnd, feasible,
                cheapest.has ? cheapest.C : -1, rootL, Bud, feasible ? pointsOf(best.G, best.C, best.E) : 0.0, elapsed(), dpBad);
    }
    return 0;
}
