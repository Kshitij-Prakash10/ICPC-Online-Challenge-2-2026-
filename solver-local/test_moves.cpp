// Differential move test: every block move (L = 1..4, every start, every
// destination) on small random schedules is checked against full recomputation.
//  * legality predicted by Search::sweep() == structural validity of the
//    rebuilt permutation (original windows + precedence), for EVERY destination
//  * predicted dC, dG, dE == recomputed differences (exact integers)
//  * Search::dlog == log(points'/points) for positive-quality states
//  * Search::apply() reproduces the rebuilt permutation and running totals
// Instances include asymmetric S/R, zero outputs, fixed-position agents,
// moves touching both ends and adjacent blocks (t = s-1, t = s+L).
// Build: g++ -std=c++17 -O2 -o test_moves test_moves.cpp
// Usage: ./test_moves [instances=3000] [seed=1]
#define LOCAL_NO_MAIN
#include "main.cpp"

static uint64_t rs;
static uint64_t nxt() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static int rnd(int a, int b) { return a + (int)(nxt() % (uint64_t)(b - a + 1)); }

static Inst randomInst(int n, vector<int>& planted) {
    Inst I;
    I.n = n;
    I.L0 = rnd(1, 50);
    planted.resize(n);
    iota(planted.begin(), planted.end(), 0);
    for (int i = n - 1; i > 0; i--) swap(planted[i], planted[rnd(0, i)]);
    vector<int> ppos(n);
    for (int k = 0; k < n; k++) ppos[planted[k]] = k;
    I.Q.resize(n); I.o.resize(n); I.w.resize(n); I.pout.resize(n);
    for (int i = 0; i < n; i++) {
        I.Q[i] = rnd(0, 3) == 0 ? 0 : rnd(0, 100000);
        I.o[i] = rnd(0, 4) == 0 ? 0 : rnd(1, 50000);
        I.w[i] = rnd(1, 10000);
        I.pout[i] = rnd(1, 10000);
        I.Qsum += I.Q[i];
    }
    I.S.assign(n * n, 0); I.R.assign(n * n, 0);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            if (i != j) {   // strongly asymmetric: independent draws per direction
                I.S[i * n + j] = rnd(0, 2) == 0 ? 0 : rnd(0, 100000);
                I.R[i * n + j] = rnd(0, 1000);
            }
    int dens = rnd(0, 3);
    for (int a = 0; a < n; a++)
        for (int b = a + 1; b < n; b++)
            if (rnd(0, 9) < dens) I.edges.push_back({planted[a], planted[b]});
    I.m = (int)I.edges.size();
    I.pred.assign(n, {}); I.succ.assign(n, {});
    for (auto& e : I.edges) { I.succ[e.first].push_back(e.second); I.pred[e.second].push_back(e.first); }
    I.l.resize(n); I.r.resize(n);
    for (int i = 0; i < n; i++) {
        int p = ppos[i], kind = rnd(0, 5);
        if (kind == 0) { I.l[i] = I.r[i] = p; }                       // fixed position
        else if (kind <= 2) { I.l[i] = max(0, p - rnd(0, 2)); I.r[i] = min(n - 1, p + rnd(0, 2)); }
        else { I.l[i] = 0; I.r[i] = n - 1; }
    }
    for (int i = 0; i < n; i++) I.C0 += I.w[i] * I.L0 + I.pout[i] * I.o[i];
    I.B = (ll)4e18;   // budget irrelevant for structural deltas
    tighten(I);
    return I;
}

// Random structurally valid permutation: guarded construction with random keys.
static vector<int> randomValid(const Inst& I) {
    vector<double> key(I.n);
    for (auto& k : key) k = (double)(nxt() % 1000003);
    return construct(I, [&](int v, int, int) { return key[v]; }, nullptr, 1000, nullptr);
}

int main(int argc, char** argv) {
    int cases = argc > 1 ? atoi(argv[1]) : 3000;
    rs = argc > 2 ? strtoull(argv[2], 0, 10) * 0x9E3779B97F4A7C15ULL + 1 : 88172645463325252ULL;
    ll tested = 0, illegalChecked = 0, logChecked = 0, fails = 0, perms = 0;
    ll endpointMoves = 0, adjacentMoves = 0, fixedAgentsSeen = 0;
    for (int c = 0; c < cases; c++) {
        int n = rnd(2, 9);
        vector<int> planted;
        Inst I = randomInst(n, planted);
        for (int i = 0; i < n; i++) fixedAgentsSeen += I.l[i] == I.r[i];
        for (int rep = 0; rep < 4; rep++) {
            vector<int> base = rep == 0 ? planted : randomValid(I);
            if ((int)base.size() != n) { printf("FAIL construct returned incomplete order\n"); fails++; continue; }
            Eval e0 = evaluate(I, base);
            if (!e0.structValid) { printf("FAIL base invalid (%s)\n", e0.reason.c_str()); fails++; continue; }
            perms++;
            Search S(I);
            S.load(base);
            for (int L = 1; L <= 4 && L < n; L++)
                for (int s = 0; s + L <= n; s++) {
                    map<int, array<ll, 3>> pred;
                    S.sweep(s, L, [&](int t, ll dC, ll dG, ll dE) { pred[t] = {dC, dG, dE}; return true; });
                    for (int t = 0; t < n; t++) {
                        if (t >= s && t < s + L) continue;
                        vector<int> q = base;
                        if (t > s) rotate(q.begin() + s, q.begin() + s + L, q.begin() + t + 1);
                        else rotate(q.begin() + t, q.begin() + s, q.begin() + s + L);
                        Eval e1 = evaluate(I, q);
                        bool predicted = pred.count(t);
                        if (predicted != e1.structValid) {
                            printf("FAIL legality n=%d s=%d L=%d t=%d predicted=%d actual=%d (%s)\n", n, s, L, t,
                                   (int)predicted, (int)e1.structValid, e1.reason.c_str());
                            fails++;
                            continue;
                        }
                        if (!predicted) { illegalChecked++; continue; }
                        auto d = pred[t];
                        tested++;
                        if (s == 0 || s + L == n || t == 0 || t == n - 1) endpointMoves++;
                        if (t == s - 1 || t == s + L) adjacentMoves++;
                        if (d[0] != e1.cost - e0.cost || d[1] != e1.G - e0.G || d[2] != e1.E - e0.E) {
                            printf("FAIL delta n=%d s=%d L=%d t=%d pred=(%lld,%lld,%lld) true=(%lld,%lld,%lld)\n", n,
                                   s, L, t, d[0], d[1], d[2], e1.cost - e0.cost, e1.G - e0.G, e1.E - e0.E);
                            fails++;
                            continue;
                        }
                        // exact log-score change for positive-quality states (budget set huge,
                        // so use a finite pseudo budget for the check)
                        ll H0 = I.Qsum + e0.G, H1 = I.Qsum + e1.G;
                        if (H0 > 0 && H1 > 0) {
                            Inst J = I;
                            J.B = max<ll>(1, e0.cost + e1.cost);
                            Search T(J);
                            T.load(base);
                            double dl = T.dlog(H0, d[1], d[0], d[2]);
                            long double ref = logl(pointsOf(J, e1.cost, e1.G, e1.E)) - logl(pointsOf(J, e0.cost, e0.G, e0.E));
                            if (fabsl(ref - dl) > 1e-9) {
                                printf("FAIL dlog n=%d pred=%.12f ref=%.12Lf\n", n, dl, ref);
                                fails++;
                            }
                            logChecked++;
                        }
                        // apply on a copy and compare
                        Search A(I);
                        A.load(base);
                        A.apply(s, L, t, d[0], d[1], d[2]);
                        bool posOK = true;
                        for (int k = 0; k < n; k++) posOK &= A.pos[A.perm[k]] == k;
                        if (A.perm != q || !posOK || A.cost != e1.cost || A.G != e1.G || A.E != e1.E) {
                            printf("FAIL apply n=%d s=%d L=%d t=%d\n", n, s, L, t);
                            fails++;
                        }
                    }
                }
        }
    }
    printf("instances=%d permutations=%lld legal_move_deltas_checked=%lld (endpoint=%lld adjacent=%lld) "
           "illegal_destinations_confirmed=%lld dlog_checked=%lld fixed_agents=%lld failures=%lld\n",
           cases, perms, tested, endpointMoves, adjacentMoves, illegalChecked, logChecked, fixedAgentsSeen, fails);
    return fails ? 1 : 0;
}
