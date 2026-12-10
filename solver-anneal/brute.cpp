// Exhaustive oracle for small N (<= 10): enumerates all permutations, scores like local_scorer.
// usage: brute < instance   -> prints "struct=<0|1> feas=<0|1> best=<points> nstruct=<count>"
#include <bits/stdc++.h>
using namespace std;
int main() {
    int n; long long L0, B; cin >> n >> L0 >> B;
    vector<long double> q(n); vector<long long> o(n), w(n), po(n); long double qs = 0;
    for (int i = 0; i < n; i++) { cin >> q[i] >> o[i] >> w[i] >> po[i]; qs += q[i]; }
    vector<vector<long double>> S(n, vector<long double>(n)), R = S;
    for (auto& r : S) for (auto& x : r) cin >> x;
    for (auto& r : R) for (auto& x : r) cin >> x;
    int m; cin >> m; vector<pair<int,int>> e(m);
    for (auto& [a, b] : e) { cin >> a >> b; a--; b--; }
    vector<int> l(n), r(n); for (int i = 0; i < n; i++) cin >> l[i] >> r[i];
    vector<int> p(n); iota(p.begin(), p.end(), 0);
    bool st = false, fe = false; long double best = -1; long long ns = 0;
    vector<int> pos(n);
    do {
        bool ok = true;
        for (int k = 0; k < n && ok; k++) { pos[p[k]] = k; if (k + 1 < l[p[k]] || k + 1 > r[p[k]]) ok = false; }
        if (!ok) continue;
        for (auto [a, b] : e) if (pos[a] >= pos[b]) { ok = false; break; }
        if (!ok) continue;
        st = true; ns++;
        long long ctx = L0, c = 0; long double g = 0, rk = 0;
        for (int k = 0; k < n; k++) { int a = p[k]; c += w[a] * ctx + po[a] * o[a]; ctx += o[a];
            if (k + 1 < n) { g += S[a][p[k + 1]]; rk += R[a][p[k + 1]]; } }
        if (c > B) continue;
        fe = true;
        long double U = qs + 100.0L * (n - 1);
        long double qual = U == 0 ? 1 : (qs + g) / U;
        long double pts = 100.0L * qual * expl(-(long double)c / B) * expl(-0.002L * rk);
        best = max(best, pts);
    } while (next_permutation(p.begin(), p.end()));
    printf("struct=%d feas=%d best=%.10Lf nstruct=%lld\n", st, fe, fe ? best : 0.0L, ns);
}
