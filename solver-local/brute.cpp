// Exhaustive oracle for small N (<= 10): enumerates every permutation that
// satisfies the ORIGINAL windows and precedence (DFS with pruning on windows,
// precedence and partial cost > B, which is monotone), scores each like
// files/local_scorer.cpp (long double) and prints
//   struct_feasible budget_feasible_count best_points best_order(1-based)
// Build: g++ -std=c++17 -O2 -o brute brute.cpp ; usage: ./brute < instance
#define LOCAL_NO_MAIN
#include "main.cpp"

static Inst I;
static vector<int> cur, bestOrd;
static vector<char> used;
static long double best = -1;
static ll structCount = 0, feasCount = 0;

static void dfs(int k, ll ctx, ll cost, ll G, ll E) {
    int n = I.n;
    if (k == n) {
        structCount++;
        if (cost > I.B) return;
        feasCount++;
        long double p = pointsOf(I, cost, G, E);
        if (p > best) { best = p; bestOrd = cur; }
        return;
    }
    for (int a = 0; a < n; a++) {
        if (used[a] || k < I.l[a] || k > I.r[a]) continue;
        bool ok = true;
        for (int u : I.pred[a]) if (!used[u]) { ok = false; break; }
        if (!ok) continue;
        ll c2 = cost + I.w[a] * ctx + I.pout[a] * I.o[a];
        // keep enumerating over-budget structural orders only to count them
        used[a] = 1; cur.push_back(a);
        ll g2 = G, e2 = E;
        if (k > 0) { g2 += I.s(cur[k - 1], a); e2 += I.rk(cur[k - 1], a); }
        dfs(k + 1, ctx + I.o[a], c2, g2, e2);
        used[a] = 0; cur.pop_back();
    }
}

int main() {
    Reader rd;
    rd.readAll(stdin);
    readInstance(I, rd);
    if (I.n > 10) { fprintf(stderr, "n too large\n"); return 2; }
    used.assign(I.n, 0);
    dfs(0, I.L0, 0, 0, 0);
    printf("%d %lld %.10Lf", structCount > 0 ? 1 : 0, feasCount, best);
    for (int a : bestOrd) printf(" %d", a + 1);
    printf("\n");
}
