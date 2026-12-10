// ICPC Online Challenge 2 (2026), Problem A -- solver-anneal (Agent 3)
// Structural constructor (window tightening + EDF), cost-repair, then either
// simulated annealing ("sa") or perturb-and-descend ("pd") on the exact log score.
// Both configurations share the constructor, move operators, timer and incumbent logic.
//
// Environment overrides (all optional; defaults are the contest configuration):
//   ANNEAL_TL      search cutoff in seconds since process start (default 4.4)
//   ANNEAL_MODE    "pd" or "sa"   (default: see DEFAULT_MODE below)
//   ANNEAL_SEED    RNG seed       (default 20260)
//   ANNEAL_T1      final temperature as fraction of T0 (default see below)
//   ANNEAL_KICK    PD kick size range "min-max" (default 2-6)
//   ANNEAL_STALL   PD descent stall limit multiplier of N (default 30)
//   ANNEAL_STATS   if set, print one line of statistics to stderr
//   ANNEAL_SELFTEST if set, run differential move tests and print report to stderr
//   ANNEAL_EDFONLY if set, print the EDF structural order (or "NONE") and exit
//   ANNEAL_NOLOOKAHEAD if set, disable the Sidney-style look-ahead constructor (ablation only)
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
typedef unsigned long long ull;

static const auto T_START = chrono::steady_clock::now();
static double elapsed() {
    return chrono::duration<double>(chrono::steady_clock::now() - T_START).count();
}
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

static vector<char> buf;
static size_t bp = 0;
static bool tok(const char*& s, size_t& len) {
    while (bp < buf.size() && (unsigned char)buf[bp] <= ' ') bp++;
    if (bp >= buf.size()) return false;
    s = &buf[bp];
    size_t st = bp;
    while (bp < buf.size() && (unsigned char)buf[bp] > ' ') bp++;
    len = bp - st;
    return true;
}
static ll readInt() {
    const char* s; size_t len;
    if (!tok(s, len)) return 0;
    ll v = 0; bool neg = false; size_t i = 0;
    if (len && s[0] == '-') { neg = true; i = 1; }
    for (; i < len; i++) v = v * 10 + (s[i] - '0');
    return neg ? -v : v;
}
static ll readMilli() { // real with <=3 decimals -> thousandths
    const char* s; size_t len;
    if (!tok(s, len)) return 0;
    ll ip = 0, fp = 0; int fd = 0; size_t i = 0;
    for (; i < len && s[i] != '.'; i++) ip = ip * 10 + (s[i] - '0');
    if (i < len && s[i] == '.') {
        for (i++; i < len; i++) if (fd < 3) { fp = fp * 10 + (s[i] - '0'); fd++; }
    }
    while (fd < 3) { fp *= 10; fd++; }
    return ip * 1000 + fp;
}

static inline int Sv(int u, int v) { return (u < 0 || v < 0) ? 0 : Sm[u * N + v]; }
static inline int Rv(int u, int v) { return (u < 0 || v < 0) ? 0 : Rm[u * N + v]; }

// ---------------------------------------------------------------- evaluator (independent)
struct Eval { bool structOk; ll cost, G, E; const char* why; };
static Eval evaluate(const vector<int>& ord) {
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
static bool greedyConstruct(int variant, double noise, vector<int>& ord) {
    ord.clear();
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
        cand.clear();
        for (int v = 0; v < N; v++) if (!placed[v] && cnt[v] == 0 && lo[v] <= k + 1 && hi[v] >= k + 1) {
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
            if (edfComplete(placed, k + 1, nullptr)) { ok = true; }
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
        ord = o; pos.assign(N, 0);
        for (int k = 0; k < N; k++) pos[ord[k]] = k;
        Eval e = evaluate(ord); C = e.cost; G = e.G; E = e.E;
    }
};

enum { OP_ADJ, OP_INS, OP_BLK, OP_ARC, OP_SWP, OP_N };
static const char* OPNAME[OP_N] = {"adj", "ins", "blk", "arc", "swp"};
struct Mv { int type; int a, len, t; ll dC, dG, dE; }; // type 0: block (a,len)->start t; type 1: swap(a,t)

static bool evalBlock(const State& s, int a, int len, int t, Mv& mv) {
    mv.type = 0; mv.a = a; mv.len = len; mv.t = t;
    if (t == a || t < 0 || t + len > N || a < 0 || a + len > N || len < 1) return false;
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
    return true;
}
static bool evalSwap(const State& s, int i, int j, Mv& mv) {
    mv.type = 1; mv.a = i; mv.t = j; mv.len = 1;
    if (i > j) swap(i, j), mv.a = i, mv.t = j;
    if (j < i + 2 || i < 0 || j >= N) return false;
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
    return true;
}
static void applyRaw(vector<int>& ord, const Mv& mv) {
    if (mv.type == 1) { swap(ord[mv.a], ord[mv.t]); return; }
    int a = mv.a, len = mv.len, t = mv.t;
    if (t < a) rotate(ord.begin() + t, ord.begin() + a, ord.begin() + a + len);
    else rotate(ord.begin() + a, ord.begin() + a + len, ord.begin() + t + len);
}
static void applyMove(State& s, const Mv& mv) {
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
static void buildNeighbours() {
    nbSucc.assign(N, {});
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
}

static double opW[OP_N] = {0.15, 0.30, 0.20, 0.20, 0.15};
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
        int x = irand(N);
        if (nbSucc[x].empty()) return false;
        int y = nbSucc[x][irand(nbSucc[x].size())];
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
    fprintf(stderr, "selftest N=%d legal=%lld illegal=%lld delta_mismatch=%lld false_illegal=%lld [adj %lld ins %lld blk %lld arc %lld swp %lld]\n",
            N, nLegal, nIll, bad, badIll, byop[0], byop[1], byop[2], byop[3], byop[4]);
}

// ---------------------------------------------------------------- main
int main() {
    {   // read all stdin
        size_t cap = 1 << 22; buf.resize(cap); size_t n = 0;
        while (true) {
            size_t r = fread(buf.data() + n, 1, cap - n, stdin);
            n += r;
            if (n < cap) { if (r == 0 || feof(stdin)) break; continue; }
            cap *= 2; buf.resize(cap);
        }
        buf.resize(n);
    }
    N = (int)readInt(); L0 = readInt(); B = readInt();
    if (N <= 0) return 0;
    if (N == 1) { printf("1\n"); return 0; }
    Qk.resize(N); O.resize(N); W.resize(N); Pout.resize(N); Qsum = 0;
    for (int i = 0; i < N; i++) { Qk[i] = readMilli(); O[i] = readInt(); W[i] = readInt(); Pout[i] = readInt(); Qsum += Qk[i]; }
    Sm.assign((size_t)N * N, 0); Rm.assign((size_t)N * N, 0);
    for (size_t i = 0; i < (size_t)N * N; i++) Sm[i] = (int)readMilli();
    for (size_t i = 0; i < (size_t)N * N; i++) Rm[i] = (int)readMilli();
    int M = (int)readInt(); edges.resize(M);
    for (auto& e : edges) { e.first = (int)readInt() - 1; e.second = (int)readInt() - 1; }
    lo0.resize(N); hi0.resize(N);
    for (int i = 0; i < N; i++) { lo0[i] = (int)readInt(); hi0[i] = (int)readInt(); }

    const char* ev;
    double TL = 4.4; if ((ev = getenv("ANNEAL_TL"))) TL = atof(ev);
    string mode = DEFAULT_MODE; if ((ev = getenv("ANNEAL_MODE"))) mode = ev;
    ull seed = 20260; if ((ev = getenv("ANNEAL_SEED"))) seed = strtoull(ev, nullptr, 10);
    double t1frac = DEFAULT_T1; if ((ev = getenv("ANNEAL_T1"))) t1frac = atof(ev);
    bool stats = getenv("ANNEAL_STATS") != nullptr;
    if ((ev = getenv("ANNEAL_KICK"))) { sscanf(ev, "%d-%d", &pdKickMin, &pdKickMax); }
    if ((ev = getenv("ANNEAL_STALL"))) pdStallMul = atoi(ev);
    rng.seed(seed);

    bool structOK = buildStructure();
    vector<int> edf;
    if (structOK) { vector<char> pl(N, 0); structOK = edfComplete(pl, 0, &edf); }
    if (getenv("ANNEAL_EDFONLY")) {
        if (!structOK) printf("NONE\n");
        else { for (int k = 0; k < N; k++) printf("%d%c", edf[k] + 1, k + 1 < N ? ' ' : '\n'); }
        return 0;
    }
    if (!structOK) { // should not happen on valid inputs; print identity
        fprintf(stderr, "no structural order found\n");
        for (int k = 0; k < N; k++) printf("%d%c", k + 1, k + 1 < N ? ' ' : '\n');
        return 0;
    }
    {   // static gain scale for heuristics
        double sAvg = 0; for (size_t i = 0; i < (size_t)N * N; i++) sAvg += Sm[i];
        sAvg /= max(1, N * (N - 1));
        Hest = max(1.0, (double)Qsum + sAvg * (N - 1));
    }
    buildNeighbours();
    if (getenv("ANNEAL_SELFTEST")) { selfTest(edf); }

    // ---- constructions
    vector<vector<int>> seeds; seeds.push_back(edf);
    vector<int> g;
    if (greedyConstruct(0, 0, g)) seeds.push_back(g);
    if (greedyConstruct(1, 0, g)) seeds.push_back(g);
    bool lookahead = getenv("ANNEAL_NOLOOKAHEAD") == nullptr; // ablation switch for testing only
    if (lookahead && greedyConstruct(2, 0, g)) seeds.push_back(g);
    State cheapest; cheapest.init(edf);
    State startS; bool haveStart = false; Key startKey{-1, -1e300};
    for (auto& o : seeds) {
        State s; s.init(o);
        if (s.C < cheapest.C) cheapest = s;
        if (s.C <= B) { Key k = keyOf(s.G, s.C, s.E); if (!haveStart || better(k, startKey)) { startS = s; startKey = k; haveStart = true; } }
    }
    int repairRounds = 0;
    double tRepairEnd = TL;
    while (!haveStart && elapsed() < tRepairEnd) {
        // cost repair from the cheapest structural order, then from noisy greedy restarts
        State s = cheapest;
        if (repairRounds > 0) {
            vector<int> o;
            if (greedyConstruct(lookahead && repairRounds % 2 ? 2 : 0, 0.05 * (repairRounds % 6), o)) s.init(o);
        }
        double slice = min(tRepairEnd, elapsed() + max(0.3, 0.15 * TL));
        repairRounds++;
        if (costRepair(s, slice)) { startS = s; haveStart = true; }
        if (s.C < cheapest.C) cheapest = s;
    }
    if (!haveStart) {
        fprintf(stderr, "FEASIBILITY FAILURE: cheapest structural cost %lld > B %lld\n", cheapest.C, B);
        const vector<int>& o = cheapest.ord;
        for (int k = 0; k < N; k++) printf("%d%c", o[k] + 1, k + 1 < N ? ' ' : '\n');
        if (stats) fprintf(stderr, "STATS mode=%s feasible=0 cost=%lld B=%lld\n", mode.c_str(), cheapest.C, B);
        return 0;
    }
    promote(startS);
    double tStart2 = elapsed();
    if (mode == "sa") runSA(startS, TL, t1frac);
    else runPD(startS, TL);

    Eval e = evaluate(bestOrd);
    if (!e.structOk || e.cost > B) { // must not happen: promote verifies
        fprintf(stderr, "final verification failed\n");
    }
    string outS; outS.reserve(N * 4);
    for (int k = 0; k < N; k++) { outS += to_string(bestOrd[k] + 1); outS += (k + 1 < N ? ' ' : '\n'); }
    fwrite(outS.data(), 1, outS.size(), stdout);
    if (stats) {
        fprintf(stderr, "STATS mode=%s seed=%llu feasible=1 t_first_feas=%.3f t_phase2=%.3f t_best=%.3f t_end=%.3f iters=%lld promotes=%lld repair_rounds=%d sa_fallback=%d worse_samples=%lld T0=%.3g T1=%.3g logkey=%d:%.9f",
                mode.c_str(), seed, tFirstFeasible, tStart2, tBest, elapsed(), ITER, nPromote, repairRounds, saFallback, nWorseSamples, T0g, T1g, bestKey.pos, bestKey.v);
        for (int k = 0; k < OP_N; k++) fprintf(stderr, " %s=%lld/%lld/%lld/%lld", OPNAME[k], ST.att[k], ST.leg[k], ST.acc[k], ST.imp[k]);
        fprintf(stderr, "\n");
    }
    return 0;
}
