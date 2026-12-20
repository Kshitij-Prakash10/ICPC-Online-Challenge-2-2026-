// Exact minimum token cost of a Problem A instance by DP over subsets (N <= 22).
// usage: exact_min < instance      -> prints "mincost <C>" (or "infeasible") and an optimal order
// The DP state is the set of placed agents; the next slot index is its popcount, so windows and
// precedence are checked exactly; cost(order) = L0*sum(w) + sum(pout*o) + sum_{i before j} o_i w_j.
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
int main() {
    int N; ll L0, B; cin >> N >> L0 >> B;
    if (N > 22) { printf("too_large\n"); return 1; }
    vector<ll> O(N), W(N), P(N); string q;
    for (int i = 0; i < N; ++i) cin >> q >> O[i] >> W[i] >> P[i];
    for (int t = 0; t < 2 * N * N; ++t) cin >> q;
    int M; cin >> M; vector<int> pm(N, 0);
    for (int e = 0; e < M; ++e) { int u, v; cin >> u >> v; pm[v - 1] |= 1 << (u - 1); }
    vector<int> lo(N), hi(N);
    for (int i = 0; i < N; ++i) { cin >> lo[i] >> hi[i]; --lo[i]; --hi[i]; }
    int F = 1 << N;
    vector<ll> dp(F, LLONG_MAX), os(F, 0); vector<signed char> par(F, -1);
    for (int m = 1; m < F; ++m) { int b = __builtin_ctz(m); os[m] = os[m & (m - 1)] + O[b]; }
    dp[0] = 0;
    for (int m = 0; m < F; ++m) {
        if (dp[m] == LLONG_MAX) continue;
        int k = __builtin_popcount(m);
        for (int x = 0; x < N; ++x) {
            if (m >> x & 1 || (pm[x] & m) != pm[x] || k < lo[x] || k > hi[x]) continue;
            ll v = dp[m] + os[m] * W[x]; int nm = m | 1 << x;
            if (v < dp[nm]) { dp[nm] = v; par[nm] = x; }
        }
    }
    if (dp[F - 1] == LLONG_MAX) { printf("infeasible\n"); return 0; }
    ll fixed = 0; for (int i = 0; i < N; ++i) fixed += L0 * W[i] + P[i] * O[i];
    printf("mincost %lld\n", dp[F - 1] + fixed);
    vector<int> ord(N); int m = F - 1;
    for (int t = N - 1; t >= 0; --t) { int x = par[m]; ord[t] = x; m ^= 1 << x; }
    for (int t = 0; t < N; ++t) printf("%d%c", ord[t] + 1, t + 1 < N ? ' ' : '\n');
}
