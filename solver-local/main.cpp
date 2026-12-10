// solver-local/main.cpp -- deterministic insertion + block-relocation search
// ICPC Online Challenge 2 (2026), Problem A.
//
// Pipeline:
//   parse (fixed-point thousandths) -> window tightening (closure counts + edge
//   propagation) -> several guarded constructions (EDF, Smith, lower-bound
//   rowDiff, gain/risk-aware mixes) -> cost repair (cost-only descent) for seeds
//   over budget -> exact log-score descent with order-preserving block moves of
//   length 1..MAXBLK -> optional deterministic restarts (other seeds, then
//   seeded ILS kicks) -> re-verify the best stored order and print it.
//
// Runtime options (environment variables, all optional; defaults are the
// contest configuration):
//   LOCAL_CUTOFF   search cutoff in seconds measured from process start (4.4)
//   LOCAL_MAXBLK   maximum block length 1..4 (4); 1 = insertion only
//   LOCAL_STRAT    best | first (first)
//   LOCAL_RESTART  0 | 1 (1)
//   LOCAL_VERBOSE  1 prints statistics to stderr
//   LOCAL_DESCENT  0 disables all descent (seed + repair baseline)
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
typedef bitset<512> BS;

static chrono::steady_clock::time_point g_t0 = chrono::steady_clock::now();
static inline double elapsed() {
    return chrono::duration<double>(chrono::steady_clock::now() - g_t0).count();
}

// ---------------------------------------------------------------- input ----
struct Reader {
    vector<char> buf;
    size_t p = 0;
    void readAll(FILE* f) {
        static char tmp[1 << 16];
        size_t r;
        while ((r = fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + r);
    }
    void skip() { while (p < buf.size() && isspace((unsigned char)buf[p])) p++; }
    ll readInt() {
        skip();
        bool neg = false;
        if (p < buf.size() && (buf[p] == '-' || buf[p] == '+')) neg = buf[p++] == '-';
        ll v = 0;
        while (p < buf.size() && isdigit((unsigned char)buf[p])) v = v * 10 + (buf[p++] - '0');
        return neg ? -v : v;
    }
    // real with <= 3 decimals -> integer thousandths (extra digits rounded)
    ll readMilli() {
        skip();
        ll ip = 0;
        while (p < buf.size() && isdigit((unsigned char)buf[p])) ip = ip * 10 + (buf[p++] - '0');
        ll fr = 0;
        int d = 0;
        bool up = false;
        if (p < buf.size() && buf[p] == '.') {
            p++;
            int seen = 0;
            while (p < buf.size() && isdigit((unsigned char)buf[p])) {
                if (seen < 3) { fr = fr * 10 + (buf[p] - '0'); d++; }
                else if (seen == 3) up = buf[p] >= '5';
                seen++;
                p++;
            }
        }
        while (d < 3) { fr *= 10; d++; }
        return ip * 1000 + fr + (up ? 1 : 0);
    }
};

// ------------------------------------------------------------- instance ----
struct Inst {
    int n = 0, m = 0;
    ll L0 = 0, B = 0;
    vector<ll> Q, o, w, pout;           // Q in thousandths
    vector<int> S, R;                   // n*n, thousandths
    vector<pair<int, int>> edges;       // 0-based
    vector<int> l, r;                   // original windows, 0-based positions
    vector<int> lo, hi;                 // tightened windows, 0-based positions
    vector<vector<int>> pred, succ;
    vector<BS> anc, desc;
    vector<ll> diff;                    // n*n, rowDiff lower-bound increments
    ll Qsum = 0, C0 = 0;
    bool structOK = true;
    inline int s(int a, int b) const { return S[a * n + b]; }
    inline int rk(int a, int b) const { return R[a * n + b]; }
};

static void readInstance(Inst& I, Reader& rd) {
    I.n = (int)rd.readInt();
    I.L0 = rd.readInt();
    I.B = rd.readInt();
    int n = I.n;
    I.Q.assign(n, 0); I.o.assign(n, 0); I.w.assign(n, 0); I.pout.assign(n, 0);
    for (int i = 0; i < n; i++) {
        I.Q[i] = rd.readMilli();
        I.o[i] = rd.readInt();
        I.w[i] = rd.readInt();
        I.pout[i] = rd.readInt();
        I.Qsum += I.Q[i];
    }
    I.S.assign((size_t)n * n, 0);
    I.R.assign((size_t)n * n, 0);
    for (size_t k = 0; k < (size_t)n * n; k++) I.S[k] = (int)rd.readMilli();
    for (size_t k = 0; k < (size_t)n * n; k++) I.R[k] = (int)rd.readMilli();
    I.m = (int)rd.readInt();
    I.edges.resize(I.m);
    I.pred.assign(n, {}); I.succ.assign(n, {});
    for (auto& e : I.edges) {
        e.first = (int)rd.readInt() - 1;
        e.second = (int)rd.readInt() - 1;
        I.succ[e.first].push_back(e.second);
        I.pred[e.second].push_back(e.first);
    }
    I.l.assign(n, 0); I.r.assign(n, n - 1);
    for (int i = 0; i < n; i++) {
        I.l[i] = (int)rd.readInt() - 1;
        I.r[i] = (int)rd.readInt() - 1;
    }
    for (int i = 0; i < n; i++) I.C0 += I.w[i] * I.L0 + I.pout[i] * I.o[i];
}

// Tighten windows: closure counts plus forward/backward edge propagation.
static void tighten(Inst& I) {
    int n = I.n;
    vector<int> indeg(n), topo;
    for (int v = 0; v < n; v++) indeg[v] = (int)I.pred[v].size();
    for (int v = 0; v < n; v++) if (!indeg[v]) topo.push_back(v);
    for (size_t h = 0; h < topo.size(); h++)
        for (int y : I.succ[topo[h]]) if (--indeg[y] == 0) topo.push_back(y);
    if ((int)topo.size() != n) { I.structOK = false; topo.clear(); for (int v = 0; v < n; v++) topo.push_back(v); }
    I.anc.assign(n, BS()); I.desc.assign(n, BS());
    for (int v : topo) for (int u : I.pred[v]) { I.anc[v] |= I.anc[u]; I.anc[v].set(u); }
    for (int h = n - 1; h >= 0; h--) {
        int u = topo[h];
        for (int v : I.succ[u]) { I.desc[u] |= I.desc[v]; I.desc[u].set(v); }
    }
    I.lo = I.l; I.hi = I.r;
    for (int v : topo) {
        I.lo[v] = max(I.lo[v], (int)I.anc[v].count());
        for (int u : I.pred[v]) I.lo[v] = max(I.lo[v], I.lo[u] + 1);
    }
    for (int h = n - 1; h >= 0; h--) {
        int u = topo[h];
        I.hi[u] = min(I.hi[u], n - 1 - (int)I.desc[u].count());
        for (int v : I.succ[u]) I.hi[u] = min(I.hi[u], I.hi[v] - 1);
    }
    for (int v = 0; v < n; v++) if (I.lo[v] > I.hi[v]) I.structOK = false;
    // rowDiff matrix for the admissible cost lower bound (SOLVER_README 2.4)
    I.diff.assign((size_t)n * n, 0);
    for (int x = 0; x < n; x++)
        for (int y = 0; y < n; y++) {
            if (x == y) continue;
            ll xy = I.o[x] * I.w[y], yx = I.o[y] * I.w[x];
            ll base;
            if (I.anc[y][x] || I.hi[x] < I.lo[y]) base = xy;
            else if (I.anc[x][y] || I.hi[y] < I.lo[x]) base = yx;
            else base = min(xy, yx);
            I.diff[(size_t)x * n + y] = xy - base;
        }
}

// ------------------------------------------------------------ evaluator ----
struct Eval {
    bool structValid = false, budgetOK = false;
    string reason;
    ll cost = 0, G = 0, E = 0;
};

// Independent O(N+M) evaluator against the ORIGINAL windows; cost by streaming.
static Eval evaluate(const Inst& I, const vector<int>& perm) {
    Eval ev;
    int n = I.n;
    if ((int)perm.size() != n) { ev.reason = "size"; return ev; }
    vector<int> pos(n, -1);
    for (int k = 0; k < n; k++) {
        int a = perm[k];
        if (a < 0 || a >= n) { ev.reason = "range"; return ev; }
        if (pos[a] >= 0) { ev.reason = "duplicate"; return ev; }
        pos[a] = k;
        if (k < I.l[a] || k > I.r[a]) { ev.reason = "window"; return ev; }
    }
    for (auto& e : I.edges) if (pos[e.first] >= pos[e.second]) { ev.reason = "precedence"; return ev; }
    ev.structValid = true;
    ll ctx = I.L0;
    for (int k = 0; k < n; k++) {
        int a = perm[k];
        ev.cost += I.w[a] * ctx + I.pout[a] * I.o[a];
        ctx += I.o[a];
        if (k + 1 < n) { ev.G += I.s(a, perm[k + 1]); ev.E += I.rk(a, perm[k + 1]); }
    }
    ev.budgetOK = ev.cost <= I.B;
    if (!ev.budgetOK) ev.reason = "budget";
    return ev;
}

static long double pointsOf(const Inst& I, ll cost, ll G, ll E) {
    long double U = (long double)I.Qsum / 1000.0L + 100.0L * (I.n - 1);
    long double q = U == 0 ? 1 : ((long double)(I.Qsum + G) / 1000.0L) / U;
    return 100.0L * q * expl(-(long double)cost / I.B) * expl(-0.002L * ((long double)E / 1000.0L));
}

// Comparable key of a complete state: (H>0, value). value = log H - C/B - 0.002E
// for H>0 and the neutral -C/B - 0.002E for H==0 (all those score 0 points).
struct Key {
    int hpos = -1;
    double v = -1e300;
    bool operator>(const Key& o) const { return hpos != o.hpos ? hpos > o.hpos : v > o.v + 1e-12; }
};
static Key keyOf(const Inst& I, ll cost, ll G, ll E) {
    Key k;
    ll H = I.Qsum + G;
    double rest = -(double)cost / (double)I.B - 0.002 * (double)E / 1000.0;
    if (I.n == 1 && I.Qsum == 0) { k.hpos = 1; k.v = rest; return k; } // U == 0: quality 1
    k.hpos = H > 0;
    k.v = H > 0 ? log((double)H) + rest : rest;
    return k;
}

// ------------------------------------------------------ EDF and oracles ----
struct Structural {
    const Inst& I;
    int n;
    vector<int> indeg;
    explicit Structural(const Inst& I_) : I(I_), n(I_.n), indeg(I_.n) {}

    // Complete the prefix (agents with placed[]=1 occupy slots 0..k-1) by EDF.
    // Returns true iff it succeeds; with propagated windows this decides
    // completability exactly. out (optional) receives the completion.
    bool edfFrom(int k, const vector<char>& placed, vector<int>* out) {
        typedef pair<int, int> PI;
        priority_queue<PI, vector<PI>, greater<PI>> waiting, ready;   // (lo,id) / (hi,id)
        for (int v = 0; v < n; v++) {
            if (placed[v]) continue;
            int c = 0;
            for (int u : I.pred[v]) c += !placed[u];
            indeg[v] = c;
            if (!c) waiting.push({I.lo[v], v});
        }
        for (int slot = k; slot < n; slot++) {
            while (!waiting.empty() && waiting.top().first <= slot) {
                int v = waiting.top().second; waiting.pop();
                ready.push({I.hi[v], v});
            }
            if (ready.empty()) return false;
            int x = ready.top().second; ready.pop();
            if (I.hi[x] < slot) return false;
            if (out) out->push_back(x);
            for (int y : I.succ[x]) if (!placed[y] && --indeg[y] == 0) waiting.push({I.lo[y], y});
        }
        return true;
    }
};

// Guarded greedy construction. keyfn(x, prev, k) -> double (smaller is better).
// At each slot, the earliest-deadline ready agent is always safe; any other
// candidate is accepted only if the EDF prefix oracle can complete the prefix.
template <class KeyFn>
static vector<int> construct(const Inst& I, KeyFn keyfn, vector<ll>* rowSum, int maxTries, ll* oracleCalls) {
    int n = I.n;
    Structural st(I);
    vector<char> placed(n, 0);
    vector<int> rem(n), perm;
    for (int v = 0; v < n; v++) rem[v] = (int)I.pred[v].size();
    vector<int> avail;
    for (int v = 0; v < n; v++) if (!rem[v]) avail.push_back(v);
    int prev = -1;
    vector<pair<double, int>> cand;
    for (int k = 0; k < n; k++) {
        cand.clear();
        int e = -1;
        for (int v : avail) {
            if (I.lo[v] > k) continue;
            if (e < 0 || I.hi[v] < I.hi[e] || (I.hi[v] == I.hi[e] && v < e)) e = v;
            cand.push_back({keyfn(v, prev, k), v});
        }
        if (e < 0) return {};  // structurally infeasible (should not happen)
        int choice = e;
        if (I.hi[e] > k) {
            sort(cand.begin(), cand.end());
            int tries = 0;
            for (auto& c : cand) {
                int x = c.second;
                if (x == e) { choice = e; break; }
                if (tries++ >= maxTries) break;
                placed[x] = 1;
                if (oracleCalls) ++*oracleCalls;
                bool ok = st.edfFrom(k + 1, placed, nullptr);
                placed[x] = 0;
                if (ok) { choice = x; break; }
            }
        }
        int x = choice;
        placed[x] = 1;
        perm.push_back(x);
        avail.erase(find(avail.begin(), avail.end(), x));
        for (int y : I.succ[x]) if (--rem[y] == 0) avail.push_back(y);
        if (rowSum) for (int y = 0; y < n; y++) if (!placed[y]) (*rowSum)[y] -= I.diff[(size_t)y * n + x];
        prev = x;
    }
    return perm;
}

// ------------------------------------------------------------- search -----
struct Options {
    double cutoff = 4.4;
    int maxBlk = 4;
    bool firstImp = true;
    bool restart = true;
    bool descent = true;   // false: constructions + cost repair only (baseline)
    bool verbose = false;
};

struct Search {
    const Inst& I;
    int n;
    vector<int> perm, pos;
    ll cost = 0, G = 0, E = 0;
    // statistics
    ll evals = 0, applies = 0, logCalls = 0;
    double applyTime = 0;

    explicit Search(const Inst& I_) : I(I_), n(I_.n) {}

    void load(const vector<int>& p) {
        perm = p;
        pos.assign(n, 0);
        for (int k = 0; k < n; k++) pos[perm[k]] = k;
        Eval ev = evaluate(I, perm);
        cost = ev.cost; G = ev.G; E = ev.E;
    }

    // Enumerate every legal destination of block perm[s..s+L-1] (order kept).
    // f(t, dC, dG, dE) is called for each; returning false stops the sweep.
    // Moving right: crossed segment M = perm[s+L..t]; result ... M A ...
    // Moving left : crossed segment M = perm[t..s-1]; result ... A M ...
    // Legality is checked against tightened windows (implied by the original
    // constraints) and the transitive closure; every check is monotone in |M|,
    // so the first failure ends the sweep in that direction.
    template <class F>
    void sweep(int s, int L, F&& f) {
        const int* P = perm.data();
        int a0 = P[s], ae = P[s + L - 1];
        ll OA = 0, WA = 0;
        BS du, au;
        int maxR = INT_MAX, maxLft = INT_MAX;
        for (int i = s; i < s + L; i++) {
            int a = P[i];
            OA += I.o[a]; WA += I.w[a];
            du |= I.desc[a]; au |= I.anc[a];
            maxR = min(maxR, I.hi[a] - i);
            maxLft = min(maxLft, i - I.lo[a]);
        }
        int p = s > 0 ? P[s - 1] : -1, nx = s + L < n ? P[s + L] : -1;
        ll remG = 0, remE = 0;
        if (p >= 0) { remG -= I.s(p, a0); remE -= I.rk(p, a0); }
        if (nx >= 0) { remG -= I.s(ae, nx); remE -= I.rk(ae, nx); }
        if (p >= 0 && nx >= 0) { remG += I.s(p, nx); remE += I.rk(p, nx); }
        // right
        {
            ll OM = 0, WM = 0;
            for (int t = s + L; t < n; t++) {
                int c = P[t];
                int k = t - s - L + 1;
                if (k > maxR) break;
                if (t - L < I.lo[c]) break;
                if (du[c]) break;
                OM += I.o[c]; WM += I.w[c];
                ll dC = OM * WA - OA * WM;
                int d = t + 1 < n ? P[t + 1] : -1;
                ll dG = remG + I.s(c, a0), dE = remE + I.rk(c, a0);
                if (d >= 0) { dG += I.s(ae, d) - I.s(c, d); dE += I.rk(ae, d) - I.rk(c, d); }
                ++evals;
                if (!f(t, dC, dG, dE)) return;
            }
        }
        // left
        {
            ll OM = 0, WM = 0;
            for (int t = s - 1; t >= 0; t--) {
                int c = P[t];
                int k = s - t;
                if (k > maxLft) break;
                if (t + L > I.hi[c]) break;
                if (au[c]) break;
                OM += I.o[c]; WM += I.w[c];
                ll dC = OA * WM - OM * WA;
                int cp = t > 0 ? P[t - 1] : -1;
                ll dG = remG + I.s(ae, c), dE = remE + I.rk(ae, c);
                if (cp >= 0) { dG += I.s(cp, a0) - I.s(cp, c); dE += I.rk(cp, a0) - I.rk(cp, c); }
                ++evals;
                if (!f(t, dC, dG, dE)) return;
            }
        }
    }

    // Apply block move (s, L) -> destination t as produced by sweep().
    void apply(int s, int L, int t, ll dC, ll dG, ll dE) {
        auto t1 = chrono::steady_clock::now();
        int a, b;
        if (t > s) { rotate(perm.begin() + s, perm.begin() + s + L, perm.begin() + t + 1); a = s; b = t; }
        else { rotate(perm.begin() + t, perm.begin() + s, perm.begin() + s + L); a = t; b = s + L - 1; }
        for (int k = a; k <= b; k++) pos[perm[k]] = k;
        cost += dC; G += dG; E += dE;
        ++applies;
        applyTime += chrono::duration<double>(chrono::steady_clock::now() - t1).count();
    }

    // Exact change of log score; +/-inf conventions for H crossing zero.
    inline double dlog(ll H, ll dG, ll dC, ll dE) {
        double rest = -(double)dC / (double)I.B - 0.002 * (double)dE / 1000.0;
        ll H2 = H + dG;
        if (H > 0 && H2 > 0) { ++logCalls; return log1p((double)dG / (double)H) + rest; }
        if (H == 0 && H2 == 0) return rest;
        if (H == 0) return 1e30 + rest;
        return -1e30;
    }
};

enum Obj { OBJ_COST, OBJ_SCORE };
static const double EPS = 1e-12;

// Local descent. OBJ_COST: minimise cost (stops as soon as cost <= B when
// stopAtBudget). OBJ_SCORE: maximise exact log score subject to cost <= B.
// Returns number of applied moves.
static ll descend(Search& S, Obj obj, int maxBlk, bool firstImp, double deadline, bool stopAtBudget = true) {
    const Inst& I = S.I;
    int n = S.n;
    ll moves = 0;
    if (n < 2) return 0;
    if (obj == OBJ_COST && stopAtBudget && S.cost <= I.B) return 0;
    auto value = [&](ll dC, ll dG, ll dE, ll H, double bestV, bool& ok) -> double {
        if (obj == OBJ_COST) { ok = dC < 0; return (double)(-dC); }
        if (S.cost + dC > I.B) { ok = false; return 0; }
        // cheap upper bound: log1p(x) <= x
        if (H > 0 && H + dG > 0) {
            double ub = (double)dG / (double)H - (double)dC / (double)I.B - 0.002 * (double)dE / 1000.0;
            if (ub <= bestV) { ok = false; return 0; }
        }
        double v = S.dlog(H, dG, dC, dE);
        ok = v > EPS;
        return v;
    };
    if (!firstImp) {
        while (elapsed() < deadline) {
            double bestV = EPS;
            int bs = -1, bL = 0, bt = 0;
            ll bC = 0, bG = 0, bE = 0;
            ll H = I.Qsum + S.G;
            for (int L = 1; L <= maxBlk && L < n; L++) {
                for (int s = 0; s + L <= n; s++) {
                    S.sweep(s, L, [&](int t, ll dC, ll dG, ll dE) {
                        bool ok;
                        double v = value(dC, dG, dE, H, bestV, ok);
                        if (ok && v > bestV) { bestV = v; bs = s; bL = L; bt = t; bC = dC; bG = dG; bE = dE; }
                        return true;
                    });
                }
                if (elapsed() >= deadline) break;
            }
            if (bs < 0) break;
            S.apply(bs, bL, bt, bC, bG, bE);
            moves++;
            if (obj == OBJ_COST && stopAtBudget && S.cost <= I.B) break;
        }
        return moves;
    }
    // first improvement, circular over (s, L)
    int s = 0, L = 1, sinceImp = 0;
    int total = 0;
    for (int LL = 1; LL <= maxBlk && LL < n; LL++) total += n - LL + 1;
    int cnt = 0;
    while (sinceImp < total) {
        if ((++cnt & 63) == 0 && elapsed() >= deadline) break;
        if (s + L <= n && L < n) {
            ll H = I.Qsum + S.G;
            bool applied = false;
            int ft = 0; ll fC = 0, fG = 0, fE = 0;
            S.sweep(s, L, [&](int t, ll dC, ll dG, ll dE) {
                bool ok;
                value(dC, dG, dE, H, EPS, ok);
                if (ok) { applied = true; ft = t; fC = dC; fG = dG; fE = dE; return false; }
                return true;
            });
            if (applied) {
                S.apply(s, L, ft, fC, fG, fE);
                moves++;
                sinceImp = 0;
                if (obj == OBJ_COST && stopAtBudget && S.cost <= I.B) break;
                continue;  // retry same (s, L): a new block now sits at s
            }
        }
        sinceImp++;
        if (++L > maxBlk) { L = 1; if (++s >= n) s = 0; }
    }
    return moves;
}

// Random legal kick (structure always kept; budget kept when requireBudget).
static bool kick(Search& S, uint64_t& rng, int maxBlk, bool requireBudget) {
    auto nextr = [&]() { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
    int n = S.n;
    vector<array<ll, 4>> opts;
    for (int tries = 0; tries < 20; tries++) {
        int L = 1 + (int)(nextr() % (uint64_t)maxBlk);
        if (L >= n) L = 1;
        int s = (int)(nextr() % (uint64_t)(n - L + 1));
        opts.clear();
        S.sweep(s, L, [&](int t, ll dC, ll dG, ll dE) {
            if (!requireBudget || S.cost + dC <= S.I.B) opts.push_back({t, dC, dG, dE});
            return true;
        });
        if (opts.empty()) continue;
        auto& c = opts[nextr() % opts.size()];
        S.apply(s, L, (int)c[0], c[1], c[2], c[3]);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- solve ----
struct Result {
    vector<int> perm;        // 0-based; best budget-feasible if found
    bool feasible = false;
    string note;
};

static Result solve(const Inst& I, const Options& opt) {
    int n = I.n;
    Result res;
    Search S(I);
    Key bestKey;
    vector<int> bestPerm;
    vector<int> cheapestStruct;
    ll cheapestCost = LLONG_MAX;
    auto consider = [&](const vector<int>& p) {
        Eval ev = evaluate(I, p);  // full recomputation before promotion
        if (!ev.structValid) return;
        if (ev.cost < cheapestCost) { cheapestCost = ev.cost; cheapestStruct = p; }
        if (!ev.budgetOK) return;
        Key k = keyOf(I, ev.cost, ev.G, ev.E);
        if (bestPerm.empty() || k > bestKey) { bestKey = k; bestPerm = p; }
    };
    ll oracleCalls = 0;
    // ---- seeds
    vector<vector<int>> seeds;
    vector<string> seedName;
    {
        Structural st(I);
        vector<char> placed(n, 0);
        vector<int> edf;
        if (!st.edfFrom(0, placed, &edf)) {
            res.note = "EDF found no structurally feasible order";
            vector<int> p(n);
            iota(p.begin(), p.end(), 0);
            res.perm = p;
            return res;
        }
        seeds.push_back(edf); seedName.push_back("edf");
    }
    const int TRIES = 6;
    // Smith ratio (ascending o/w), ties by deadline, then id
    seeds.push_back(construct(I, [&](int v, int, int) {
        return (double)I.o[v] / (double)I.w[v] + 1e-9 * I.hi[v] / (n + 1.0);
    }, nullptr, TRIES, &oracleCalls));
    seedName.push_back("smith");
    vector<ll> rowSum0(n, 0);
    for (int x = 0; x < n; x++) for (int y = 0; y < n; y++) rowSum0[x] += I.diff[(size_t)x * n + y];
    {
        vector<ll> rs = rowSum0;
        seeds.push_back(construct(I, [&](int v, int, int) { return (double)rs[v]; }, &rs, TRIES, &oracleCalls));
        seedName.push_back("rowdiff");
    }
    double Hest;
    {
        double sumMax = 0;
        for (int i = 0; i < n; i++) { int mx = 0; for (int j = 0; j < n; j++) mx = max(mx, I.s(i, j)); sumMax += mx; }
        Hest = max(1.0, (double)I.Qsum + 0.5 * sumMax);
    }
    for (double lam : {0.5, 1.0, 2.0, 4.0}) {
        vector<ll> rs = rowSum0;
        seeds.push_back(construct(I, [&](int v, int prev, int) {
            double k = (double)rs[v] / (double)I.B;
            if (prev >= 0) k += -lam * I.s(prev, v) / Hest + 0.002 * I.rk(prev, v) / 1000.0;
            return k;
        }, &rs, TRIES, &oracleCalls));
        seedName.push_back("mix" + to_string(lam).substr(0, 3));
    }
    seeds.push_back(construct(I, [&](int v, int prev, int) {
        return prev < 0 ? 0.0 : -I.s(prev, v) / Hest + 0.002 * I.rk(prev, v) / 1000.0;
    }, nullptr, TRIES, &oracleCalls));
    seedName.push_back("nn");
    double tSeeds = elapsed();

    // ---- repair each seed to budget, rank
    struct Cand { Key k; vector<int> p; string name; bool feas; ll cost; };
    vector<Cand> cands;
    int repaired = 0;
    for (size_t i = 0; i < seeds.size(); i++) {
        if ((int)seeds[i].size() != n) continue;
        S.load(seeds[i]);
        if (S.cost > I.B) {
            descend(S, OBJ_COST, opt.maxBlk, true, opt.cutoff);
            if (S.cost <= I.B) repaired++;
        }
        consider(S.perm);
        cands.push_back({keyOf(I, S.cost, S.G, S.E), S.perm, seedName[i], S.cost <= I.B, S.cost});
        if (elapsed() > opt.cutoff) break;
    }
    // Still infeasible: full cost minimisation from the cheapest seed.
    if (bestPerm.empty() && !cheapestStruct.empty() && elapsed() < opt.cutoff) {
        S.load(cheapestStruct);
        descend(S, OBJ_COST, opt.maxBlk, false, opt.cutoff, false);
        consider(S.perm);
        if (S.cost <= I.B) cands.push_back({keyOf(I, S.cost, S.G, S.E), S.perm, "costmin", true, S.cost});
    }
    double tRepair = elapsed();
    stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
        if (a.feas != b.feas) return a.feas;
        return a.k > b.k;
    });

    // ---- descent from the best seed; then restarts
    ll descMoves = 0, kicks = 0, ilsIters = 0, ilsImp = 0;
    double tFirstDesc = 0;
    size_t seedsDescended = 0;
    if (opt.descent && !cands.empty() && cands[0].feas) {
        for (size_t i = 0; i < cands.size(); i++) {
            if (!cands[i].feas) break;
            if (i > 0 && !opt.restart) break;
            if (elapsed() >= opt.cutoff) break;
            S.load(cands[i].p);
            descMoves += descend(S, OBJ_SCORE, opt.maxBlk, opt.firstImp, opt.cutoff);
            consider(S.perm);
            seedsDescended++;
            if (i == 0) tFirstDesc = elapsed();
        }
        if (opt.restart && !bestPerm.empty()) {
            uint64_t rng = 0x9E3779B97F4A7C15ULL;
            Key cur = bestKey;
            vector<int> base = bestPerm;
            int nk = 2 + n / 100;
            while (elapsed() < opt.cutoff) {
                S.load(base);
                for (int j = 0; j < nk; j++) kicks += kick(S, rng, opt.maxBlk, true);
                descMoves += descend(S, OBJ_SCORE, opt.maxBlk, opt.firstImp, opt.cutoff);
                ilsIters++;
                Key k = keyOf(I, S.cost, S.G, S.E);
                if (k > cur) { cur = k; base = S.perm; ilsImp++; consider(S.perm); }
            }
        }
    }
    if (!bestPerm.empty()) {
        res.perm = bestPerm;
        res.feasible = true;
    } else {
        res.perm = cheapestStruct;
        res.note = "no budget-feasible order found";
    }
    if (opt.verbose) {
        Eval ev = evaluate(I, res.perm);
        fprintf(stderr,
                "[local] n=%d seeds=%zu repaired=%d oracle=%lld tSeeds=%.3f tRepair=%.3f tFirstDesc=%.3f "
                "descended=%zu moves=%lld evals=%lld logCalls=%lld applies=%lld applyTime=%.4f "
                "ils=%lld ilsImp=%lld kicks=%lld feasible=%d cost=%lld B=%lld points=%.10Lf t=%.3f %s\n",
                n, seeds.size(), repaired, oracleCalls, tSeeds, tRepair, tFirstDesc, seedsDescended,
                descMoves, S.evals, S.logCalls, S.applies, S.applyTime, ilsIters, ilsImp, kicks,
                (int)res.feasible, ev.cost, I.B, ev.budgetOK ? pointsOf(I, ev.cost, ev.G, ev.E) : 0.0L,
                elapsed(), res.note.c_str());
        for (auto& c : cands)
            fprintf(stderr, "[local]   seed %-8s feas=%d cost=%lld key=(%d,%.6f)\n", c.name.c_str(), (int)c.feas,
                    c.cost, c.k.hpos, c.k.v);
    }
    return res;
}

static Options optionsFromEnv() {
    Options o;
    if (const char* e = getenv("LOCAL_CUTOFF")) o.cutoff = atof(e);
    if (const char* e = getenv("LOCAL_MAXBLK")) o.maxBlk = max(1, min(4, atoi(e)));
    if (const char* e = getenv("LOCAL_STRAT")) o.firstImp = string(e) != "best";
    if (const char* e = getenv("LOCAL_RESTART")) o.restart = atoi(e) != 0;
    if (const char* e = getenv("LOCAL_VERBOSE")) o.verbose = atoi(e) != 0;
    if (const char* e = getenv("LOCAL_DESCENT")) o.descent = atoi(e) != 0;
    return o;
}

#ifndef LOCAL_NO_MAIN
int main() {
    // g_t0 is initialised during static initialisation, i.e. before parsing.
    Reader rd;
    rd.readAll(stdin);
    Inst I;
    readInstance(I, rd);
    if (I.n <= 1) { printf("1\n"); return 0; }
    tighten(I);
    Options opt = optionsFromEnv();
    Result res = solve(I, opt);
    // final verification of what we print (already verified on promotion)
    Eval ev = evaluate(I, res.perm);
    if (!ev.structValid || !ev.budgetOK)
        fprintf(stderr, "[local] WARNING: printing an order that is not valid (%s)\n", ev.reason.c_str());
    string out;
    out.reserve(4 * I.n);
    for (int k = 0; k < I.n; k++) {
        if (k) out += ' ';
        out += to_string(res.perm[k] + 1);
    }
    out += '\n';
    fwrite(out.data(), 1, out.size(), stdout);
    return 0;
}
#endif
