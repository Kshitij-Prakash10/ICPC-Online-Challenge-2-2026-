// Independent exhaustive oracle for small instances.
// Usage: oracle INSTANCE
// Prints: struct_feasible min_cost best_points
//   min_cost: subset DP over (precedence, original windows), N <= 22; -1 if structurally infeasible
//   best_points: exhaustive DFS over all valid orders with cost <= B, N <= 9 (else -1);
//                0 if no budget-feasible order exists.
#include <bits/stdc++.h>
using namespace std;
typedef long long ll;
int main(int argc, char** argv) {
    if (argc != 2) { cerr << "usage: oracle INSTANCE\n"; return 2; }
    ifstream in(argv[1]);
    int n; ll L0, B;
    in >> n >> L0 >> B;
    vector<long double> q(n);
    vector<ll> o(n), w(n), po(n);
    long double qs = 0;
    for (int i = 0; i < n; ++i) { in >> q[i] >> o[i] >> w[i] >> po[i]; qs += q[i]; }
    vector<vector<long double>> S(n, vector<long double>(n)), R(n, vector<long double>(n));
    for (auto& r : S) for (auto& x : r) in >> x;
    for (auto& r : R) for (auto& x : r) in >> x;
    int m; in >> m;
    vector<int> pm(n, 0);
    vector<pair<int,int>> ed(m);
    for (auto& e : ed) { in >> e.first >> e.second; --e.first; --e.second; }
    vector<int> l(n), r(n);
    for (int i = 0; i < n; ++i) { in >> l[i] >> r[i]; --l[i]; --r[i]; }
    if (n > 22) { printf("-1 -1 -1\n"); return 0; }
    for (auto& e : ed) pm[e.second] |= 1 << e.first;
    int F = 1 << n;
    vector<ll> dp(F, LLONG_MAX), os(F, 0);
    for (int s = 1; s < F; ++s) { int b = __builtin_ctz(s); os[s] = os[s & (s - 1)] + o[b]; }
    dp[0] = 0;
    for (int s = 0; s < F; ++s) {
        if (dp[s] == LLONG_MAX) continue;
        int k = __builtin_popcount(s);
        for (int x = 0; x < n; ++x) {
            if (s >> x & 1) continue;
            if ((pm[x] & s) != pm[x] || k < l[x] || k > r[x]) continue;
            ll v = dp[s] + w[x] * (L0 + os[s]) + po[x] * o[x];
            dp[s | 1 << x] = min(dp[s | 1 << x], v);
        }
    }
    ll mc = dp[F - 1];
    int feas = mc != LLONG_MAX;
    long double bestP = -1;
    if (n <= 9) {
        bestP = 0;
        vector<int> seq; vector<int> used(n, 0);
        long double U = qs + 100.0L * (n - 1);
        function<void(int, ll, ll)> rec = [&](int mask, ll ctx, ll cost) {
            int k = seq.size();
            if (cost > B) return;
            if (k == n) {
                long double g = 0, rr = 0;
                for (int t = 0; t + 1 < n; ++t) { g += S[seq[t]][seq[t + 1]]; rr += R[seq[t]][seq[t + 1]]; }
                long double qual = U == 0 ? 1 : (qs + g) / U;
                long double p = 100.0L * qual * expl(-(long double)cost / B) * expl(-0.002L * rr);
                bestP = max(bestP, p);
                return;
            }
            for (int x = 0; x < n; ++x) {
                if (mask >> x & 1) continue;
                if ((pm[x] & mask) != pm[x] || k < l[x] || k > r[x]) continue;
                seq.push_back(x);
                rec(mask | 1 << x, ctx + o[x], cost + w[x] * ctx + po[x] * o[x]);
                seq.pop_back();
            }
        };
        rec(0, L0, 0);
    }
    printf("%d %lld %.10Lf\n", feas, feas ? mc : -1LL, bestP);
    return 0;
}
