#define SOLVER_LIBRARY
#define VERIFY_MOVES
#define SEARCH_MS 10000
#include "main.cpp"
#include <cassert>
#include <random>

int main() {
    std::mt19937 rng(62065);
    int tested = 0;
    int improving = 0;
    for (int trial = 0; trial < 96; ++trial) {
        Solver s(Clock::now());
        const int n = 5 + rng() % 5;
        s.n = n;
        s.initial = 1;
        s.budget = 100000;
        s.output.resize(n);
        s.weight.resize(n);
        s.outPrice.assign(n, 1);
        s.children.resize(n);
        s.parents.resize(n);
        s.lo.resize(n);
        s.hi.resize(n);
        s.gain.resize(n * n);
        s.risk.resize(n * n);
        s.quality = 5000;
        for (int i = 0; i < n; ++i) {
            s.output[i] = rng() % 19;
            s.weight[i] = 1 + rng() % 15;
            s.fixed += s.output[i] + s.weight[i];
            s.lo[i] = i ? rng() % (i + 1) : 0;
            s.hi[i] = i + rng() % (n - i);
            for (int j = 0; j < n; ++j) {
                s.gain[i * n + j] = rng() % 100001;
                s.risk[i * n + j] = rng() % 1001;
                if (i < j && rng() % 7 == 0) {
                    s.children[i].push_back(j);
                    s.parents[j].push_back(i);
                }
            }
        }
        s.prepare();
        auto p = s.complete({}, {});
        Totals before;
        assert(s.evaluate(p, before));
        for (int width = 2; width <= std::min(8, n); ++width) {
            for (int l = 0; l + width <= n; ++l) {
                auto chosen = s.exactWindow(p, l, width);
                Totals actual;
                assert(s.evaluate(chosen, actual));
                auto brute = p;
                auto first = brute.begin() + l;
                auto last = first + width;
                std::sort(first, last);
                Int minCost = Inf;
                do {
                    Totals v;
                    if (s.evaluate(brute, v)) minCost = std::min(minCost, v.cost);
                } while (std::next_permutation(first, last));
                assert(minCost == actual.cost);
                improving += actual.cost < before.cost;
                ++tested;
            }
        }
        auto walk = p;
        auto t = before;
        for (int i = 0; i < 40; ++i) {
            s.sweep(walk, t, Solver::Policy::Perturb, 3);
            s.sweep(walk, t, Solver::Policy::Score, 3);
        }
        s.budget = before.cost;
        s.exactScoreWindow(p, 0, n);
        std::sort(p.begin(), p.end());
        double best = -std::numeric_limits<double>::infinity();
        do {
            Totals v;
            if (s.evaluate(p, v) && v.cost <= s.budget) best = std::max(best, s.score(v));
        } while (std::next_permutation(p.begin(), p.end()));
        assert(s.score(s.bestTotals) == best && !s.best.empty());
    }
    std::cout << tested << " exact windows matched brute force, " << improving
              << " improved cost, 96 full-score optima matched brute force\n";
}
