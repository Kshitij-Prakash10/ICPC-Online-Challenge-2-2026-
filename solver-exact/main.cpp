#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <limits>
#include <numeric>
#include <queue>
#include <random>
#include <vector>

using Int = int64_t;
using Clock = std::chrono::steady_clock;
constexpr int MaxN = 500;
#ifndef SEARCH_MS
#define SEARCH_MS 4400
#endif
constexpr Int Inf = std::numeric_limits<Int>::max() / 4;

struct Scanner {
    char buffer[65536];
    size_t at = 0, size = 0;
    int get() {
        if (at == size) {
            size = std::fread(buffer, 1, sizeof(buffer), stdin);
            at = 0;
            if (!size) return -1;
        }
        return buffer[at++];
    }
    Int read(bool decimal = false) {
        int c = get();
        while (c >= 0 && c <= 32) c = get();
        Int v = 0;
        while (c >= '0' && c <= '9') {
            v = 10 * v + c - '0';
            c = get();
        }
        if (!decimal) return v;
        v *= 1000;
        if (c == '.') {
            for (int place = 100; place && (c = get()) >= '0' && c <= '9'; place /= 10)
                v += place * (c - '0');
        }
        return v;
    }
};

struct Totals {
    Int cost = 0, gain = 0, risk = 0;
    Totals& operator+=(const Totals& b) {
        cost += b.cost;
        gain += b.gain;
        risk += b.risk;
        return *this;
    }
};

Totals operator+(Totals a, const Totals& b) { return a += b; }

struct Solver {
    int n = 0;
    Int initial = 0, budget = 0, quality = 0, fixed = 0;
    std::vector<Int> output, weight, outPrice, penalty, initialRow;
    std::vector<int> lo, hi, gain, risk, topological;
    std::vector<std::vector<int>> children, parents;
    std::vector<std::bitset<MaxN>> successors;
    std::vector<int> best, cheapest;
    Totals bestTotals;
    Int cheapestCost = Inf;
    Int lower = 0;
    std::mt19937 rng{385167};
    Clock::time_point deadline;

    explicit Solver(Clock::time_point t) : deadline(t + std::chrono::milliseconds(SEARCH_MS)) {}

    bool expired() const { return Clock::now() >= deadline; }
    void read() {
        Scanner in;
        n = static_cast<int>(in.read());
        initial = in.read();
        budget = in.read();
        output.resize(n);
        weight.resize(n);
        outPrice.resize(n);
        for (int i = 0; i < n; ++i) {
            quality += in.read(true);
            output[i] = in.read();
            weight[i] = in.read();
            outPrice[i] = in.read();
            fixed += initial * weight[i] + outPrice[i] * output[i];
        }
        gain.resize(n * n);
        risk.resize(n * n);
        for (int& s : gain) s = static_cast<int>(in.read(true));
        for (int& r : risk) r = static_cast<int>(in.read(true));
        children.resize(n);
        parents.resize(n);
        const int edges = static_cast<int>(in.read());
        for (int j = 0; j < edges; ++j) {
            const int a = static_cast<int>(in.read()) - 1;
            const int b = static_cast<int>(in.read()) - 1;
            children[a].push_back(b);
            parents[b].push_back(a);
        }
        lo.resize(n);
        hi.resize(n);
        for (int i = 0; i < n; ++i) {
            lo[i] = static_cast<int>(in.read()) - 1;
            hi[i] = static_cast<int>(in.read()) - 1;
        }
    }

    void prepare() {
        std::vector<int> indegree(n);
        for (int i = 0; i < n; ++i) {
            indegree[i] = static_cast<int>(parents[i].size());
            if (!indegree[i]) topological.push_back(i);
        }
        for (size_t at = 0; at < topological.size(); ++at) {
            const int x = topological[at];
            for (int y : children[x]) {
                lo[y] = std::max(lo[y], lo[x] + 1);
                if (!--indegree[y]) topological.push_back(y);
            }
        }
        successors.resize(n);
        for (auto it = topological.rbegin(); it != topological.rend(); ++it) {
            for (int y : children[*it]) {
                hi[*it] = std::min(hi[*it], hi[y] - 1);
                successors[*it] |= successors[y];
                successors[*it].set(y);
            }
        }
        lower = fixed;
        penalty.assign(n * n, 0);
        initialRow.assign(n, 0);
        for (int x = 0; x < n; ++x) {
            for (int y = x + 1; y < n; ++y) {
                const Int xy = output[x] * weight[y], yx = output[y] * weight[x];
                const Int base = successors[x][y] ? xy : successors[y][x] ? yx : std::min(xy, yx);
                lower += base;
                penalty[x * n + y] = xy - base;
                penalty[y * n + x] = yx - base;
                initialRow[x] += xy - base;
                initialRow[y] += yx - base;
            }
        }
    }

    bool evaluate(const std::vector<int>& order, Totals& t) const {
        if (static_cast<int>(order.size()) != n) return false;
        std::vector<int> pos(n, -1);
        Int context = initial;
        t = {};
        for (int k = 0; k < n; ++k) {
            const int x = order[k];
            if (x < 0 || x >= n || pos[x] != -1 || k < lo[x] || k > hi[x]) return false;
            pos[x] = k;
            t.cost += context * weight[x] + outPrice[x] * output[x];
            context += output[x];
            if (k) t += edge(order[k - 1], x);
        }
        for (int x = 0; x < n; ++x)
            for (int y : children[x])
                if (pos[x] >= pos[y]) return false;
        return true;
    }

    Totals edge(int a, int b) const {
        return a < 0 || b < 0 ? Totals{} : Totals{0, gain[a * n + b], risk[a * n + b]};
    }

    double score(const Totals& t) const {
        const Int h = quality + t.gain;
        if (!h && n != 1) return -std::numeric_limits<double>::infinity();
        return (h ? std::log(static_cast<double>(h)) : 0.0)
            - static_cast<double>(t.cost) / budget - 0.000002 * t.risk;
    }

    double delta(const Totals& t, const Totals& d) const {
        const Int h = quality + t.gain;
        const Int next = h + d.gain;
        if (!h || !next) {
            if (h == next) return 0.0;
            return next ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity();
        }
        return std::log1p(static_cast<double>(d.gain) / h)
            - static_cast<double>(d.cost) / budget - 0.000002 * d.risk;
    }

    void consider(const std::vector<int>& order) {
        Totals t;
        if (!evaluate(order, t)) return;
        if (t.cost < cheapestCost) {
            cheapest = order;
            cheapestCost = t.cost;
        }
        if (t.cost <= budget && (best.empty() || score(t) > score(bestTotals))) {
            best = order;
            bestTotals = t;
        }
    }

    // Earliest-deadline completion for a structurally legal prefix.
    std::vector<int> complete(std::vector<int> prefix, const std::bitset<MaxN>& used) const {
        std::vector<int> available;
        available.reserve(n);
        for (int x = 0; x < n; ++x) if (!used[x]) available.push_back(x);
        std::sort(available.begin(), available.end(), [&](int x, int y) { return lo[x] < lo[y]; });
        using Item = std::pair<int, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> heap;
        size_t at = 0;
        for (int k = static_cast<int>(prefix.size()); k < n; ++k) {
            while (at < available.size() && lo[available[at]] <= k) {
                const int x = available[at++];
                heap.emplace(hi[x], x);
            }
            if (heap.empty() || heap.top().first < k) return {};
            prefix.push_back(heap.top().second);
            heap.pop();
        }
        return prefix;
    }

    std::vector<int> construct(int mode) {
        std::vector<int> prefix;
        std::bitset<MaxN> used;
        std::vector<Int> row = initialRow;
        Int bound = lower;
        std::vector<int> remaining(n);
        for (int x = 0; x < n; ++x) remaining[x] = static_cast<int>(parents[x].size());
        std::vector<int> counts(n);
        for (int d : hi) ++counts[d];
        for (int k = 0; k < n; ++k) {
            if (expired()) return {};
            int due = 0, saturated = n - 1;
            for (int d = k; d < n; ++d) {
                due += counts[d];
                if (due >= d - k + 1) {
                    saturated = d;
                    break;
                }
            }
            std::vector<std::pair<double, int>> ranked;
            for (int x = 0; x < n; ++x) {
                if (used[x] || remaining[x] || lo[x] > k || hi[x] < k || hi[x] > saturated) continue;
                double key = static_cast<double>(row[x]);
                if (mode == 1) key = static_cast<double>(output[x]) / weight[x];
                if (mode >= 2) key = key * (0.75 + (rng() % 501) * 0.001) + (rng() % 1000);
                if (best.empty() && bound + row[x] > budget) key += 1e14;
                ranked.emplace_back(key, x);
            }
            std::sort(ranked.begin(), ranked.end(), [&](auto a, auto b) {
                if (a.first != b.first) return a.first < b.first;
                if (hi[a.second] != hi[b.second]) return hi[a.second] < hi[b.second];
                return a.second < b.second;
            });
            bool placed = false;
            for (auto [key, x] : ranked) {
                if (expired()) return {};
                prefix.push_back(x);
                used.set(x);
                if (!complete(prefix, used).empty()) {
                    --counts[hi[x]];
                    for (int y : children[x]) --remaining[y];
                    bound += row[x];
                    for (int y = 0; y < n; ++y) row[y] -= penalty[y * n + x];
                    placed = true;
                    break;
                }
                prefix.pop_back();
                used.reset(x);
            }
            if (!placed) return {};
        }
        return prefix;
    }

    std::vector<int> exactWindow(const std::vector<int>& order, int left, int width) const {
        const unsigned states = 1U << width;
        std::vector<Int> length(states), dp(states, Inf);
        std::vector<int> last(states, -1);
        std::vector<unsigned> need(width);
        for (int i = 0; i < width; ++i)
            for (int j = 0; j < width; ++j)
                if (successors[order[left + i]][order[left + j]]) need[j] |= 1U << i;
        dp[0] = 0;
        for (unsigned mask = 0; mask < states; ++mask) {
            if ((mask & 1023U) == 0 && expired()) return {};
            if (mask) {
                const unsigned bit = mask & (~mask + 1);
                length[mask] = length[mask ^ bit] + output[order[left + __builtin_ctz(bit)]];
            }
            if (dp[mask] == Inf) continue;
            const int k = left + __builtin_popcount(mask);
            unsigned remaining = (states - 1) ^ mask;
            while (remaining) {
                const unsigned bit = remaining & (~remaining + 1);
                remaining ^= bit;
                const int j = __builtin_ctz(bit), x = order[left + j];
                if ((need[j] & mask) != need[j] || k < lo[x] || k > hi[x]) continue;
                const Int next = dp[mask] + length[mask] * weight[x];
                if (next < dp[mask | bit]) {
                    dp[mask | bit] = next;
                    last[mask | bit] = j;
                }
            }
        }
        if (dp.back() == Inf) return {};
        auto result = order;
        unsigned mask = states - 1;
        for (int k = left + width - 1; k >= left; --k) {
            const int j = last[mask];
            result[k] = order[left + j];
            mask ^= 1U << j;
        }
        return result;
    }

    void enumerate(std::vector<int>& order, int right, int k, unsigned used,
                   const std::vector<int>& pool, const std::vector<unsigned>& need,
                   Int bound, std::vector<Int>& row) {
        if (bound > budget || expired()) return;
        if (k == right) {
            consider(order);
            return;
        }
        for (int j = 0; j < static_cast<int>(pool.size()); ++j) {
            const unsigned bit = 1U << j;
            const int x = pool[j];
            if ((used & bit) || (used & need[j]) != need[j] || k < lo[x] || k > hi[x]) continue;
            order[k] = x;
            const Int next = bound + row[j];
            for (size_t i = 0; i < pool.size(); ++i) row[i] -= penalty[pool[i] * n + x];
            enumerate(order, right, k + 1, used | bit, pool, need, next, row);
            for (size_t i = 0; i < pool.size(); ++i) row[i] += penalty[pool[i] * n + x];
        }
    }

    void exactScoreWindow(std::vector<int> order, int left, int width) {
        Totals t;
        if (!evaluate(order, t)) return;
        std::vector<int> pool(order.begin() + left, order.begin() + left + width);
        std::vector<Int> row(width);
        std::vector<unsigned> need(width);
        Int bound = t.cost;
        for (int i = 0; i < width; ++i) {
            for (int j = 0; j < width; ++j) {
                if (successors[pool[i]][pool[j]]) need[j] |= 1U << i;
                row[i] += penalty[pool[i] * n + pool[j]];
                if (i < j) bound -= penalty[pool[i] * n + pool[j]];
            }
        }
        enumerate(order, left + width, left, 0, pool, need, bound, row);
    }

    enum class Policy { Cost, Score, Perturb };
    struct Move {
        int left = 0, middle = 0, right = 0;
        Totals change;
        double value = 0;
    };

    Totals cutDelta(const std::vector<int>& p, int left, int middle, int right) const {
        const int a = p[left], b = p[middle - 1], c = p[middle], d = p[right - 1];
        const int prev = left ? p[left - 1] : -1;
        const int next = right < n ? p[right] : -1;
        const Totals old = edge(prev, a) + edge(b, c) + edge(d, next);
        const Totals added = edge(prev, c) + edge(d, a) + edge(b, next);
        return {0, added.gain - old.gain, added.risk - old.risk};
    }

    bool sweep(std::vector<int>& p, Totals& t, Policy policy, int maxWidth) {
        Move move;
        uint32_t seen = 0;
        const int offset = policy == Policy::Perturb ? static_cast<int>(rng() % n) : 0;
        const auto propose = [&](int l, int m, int r, Int dc) {
            if (policy != Policy::Cost && t.cost + dc > budget) return;
            if (policy == Policy::Cost && dc >= 0) return;
            if (policy == Policy::Perturb && rng() % ++seen != 0) return;
            Totals d = cutDelta(p, l, m, r);
            d.cost = dc;
            const double value = policy == Policy::Cost ? static_cast<double>(-dc)
                : policy == Policy::Score ? delta(t, d) : 1.0;
            if (value > move.value || policy == Policy::Perturb) move = {l, m, r, d, value};
        };
        for (int index = 0; index < n; ++index) {
            if ((index & 7) == 0 && expired()) break;
            const int i = (index + offset) % n;
            for (int b = 1; b <= maxWidth && i + b <= n; ++b) {
                Int sumO = 0, sumW = 0;
                int toLeft = i, toRight = n - i - b;
                for (int k = i; k < i + b; ++k) {
                    sumO += output[p[k]];
                    sumW += weight[p[k]];
                    toLeft = std::min(toLeft, k - lo[p[k]]);
                    toRight = std::min(toRight, hi[p[k]] - k);
                }
                for (int direction : {-1, 1}) {
                    const int reach = direction < 0 ? toLeft : toRight;
                    Int dc = 0;
                    for (int step = 1; step <= reach; ++step) {
                        const int k = direction < 0 ? i - step : i + b + step - 1;
                        const int x = p[k], newK = k - direction * b;
                        if (newK < lo[x] || newK > hi[x]) break;
                        bool crosses = false;
                        for (int j = i; j < i + b; ++j)
                            crosses |= direction < 0 ? successors[x][p[j]] : successors[p[j]][x];
                        if (crosses) break;
                        dc += direction * (output[x] * sumW - sumO * weight[x]);
                        if (direction < 0) propose(k, i, i + b, dc);
                        else propose(i, i + b, k + 1, dc);
                        if (policy == Policy::Perturb && seen >= 32) break;
                    }
                    if (policy == Policy::Perturb && seen >= 32) break;
                }
                if (policy == Policy::Perturb && seen >= 32) break;
            }
            if (policy == Policy::Perturb && seen >= 32) break;
        }
        if (!move.value) return false;
        std::rotate(p.begin() + move.left, p.begin() + move.middle, p.begin() + move.right);
        t += move.change;
#ifdef VERIFY_MOVES
        Totals actual;
        if (!evaluate(p, actual) || t.cost != actual.cost || t.gain != actual.gain || t.risk != actual.risk)
            std::abort();
#endif
        return true;
    }

    std::vector<int> solve() {
        if (n == 1) return {0};
        prepare();
        const auto edf = complete({}, {});
        consider(edf);
        auto smith = topological;
        std::sort(smith.begin(), smith.end(), [&](int x, int y) {
            const Int a = output[x] * weight[y], b = output[y] * weight[x];
            return a != b ? a < b : x < y;
        });
        consider(smith);
        if (n <= 9) {
            exactScoreWindow(edf, 0, n);
            return best.empty() ? edf : best;
        }
        consider(construct(0));
        if (best.empty()) consider(construct(1));
        if (best.empty() && n <= 19) consider(exactWindow(cheapest, 0, n));

        int restart = 0;
        while (!expired()) {
            auto order = best.empty() ? cheapest : best;
            if (order.empty()) break;
            if (best.empty() && restart % 3 == 2) {
                auto fresh = construct(2);
                if (!fresh.empty()) order = std::move(fresh);
            }
            Totals t;
            if (!evaluate(order, t)) break;
            if (t.cost <= budget && restart) {
                for (int i = 0; i < 2 + restart % 4; ++i)
                    if (!sweep(order, t, Policy::Perturb, 3)) break;
            }
            while (!expired() && t.cost > budget && sweep(order, t, Policy::Cost, 3)) {}
            consider(order);
            while (!expired() && t.cost <= budget && sweep(order, t, Policy::Score, 3)) {}
            consider(order);
#ifndef DISABLE_WINDOW
            bool acceptedRepair = false;
            if (!expired()) {
                const int width = std::min(n, 10 + (restart % 3) * 2);
                const int stride = std::max(1, width / 2);
                const int phase = restart % stride;
                const int before = static_cast<int>(best.empty());
                for (int l = phase; l < n && !expired(); l += stride) {
                    auto repaired = exactWindow(order, std::min(l, n - width), width);
                    Totals repairedTotals;
                    if (evaluate(repaired, repairedTotals) && repairedTotals.cost < t.cost) {
                        consider(repaired);
                        if (t.cost > budget || (restart % 3 == 2 && repairedTotals.cost <= budget)
                            || delta(t, {repairedTotals.cost - t.cost,
                                repairedTotals.gain - t.gain, repairedTotals.risk - t.risk}) > 0) {
                            order = std::move(repaired);
                            t = repairedTotals;
                            acceptedRepair = true;
                        }
                    }
                    if (before && t.cost <= budget) break;
                }
            }
            if (acceptedRepair) {
                while (!expired() && t.cost <= budget && sweep(order, t, Policy::Score, 3)) {}
                consider(order);
            }
            if (!expired() && t.cost <= budget) {
                const int width = std::min(n, 6);
                for (int offset = restart % 3; offset < n - width + 1 && !expired(); offset += 6)
                    exactScoreWindow(best, offset, width);
            }
#endif
            ++restart;
        }
        Totals finalTotals;
        if (evaluate(best, finalTotals) && finalTotals.cost <= budget) return best;
        return cheapest.empty() ? edf : cheapest;
    }
};

#ifndef SOLVER_LIBRARY
int main() {
    Solver solver(Clock::now());
    solver.read();
    if (!solver.n) return 0;
    const auto order = solver.solve();
    for (size_t k = 0; k < order.size(); ++k)
        std::cout << order[k] + 1 << (k + 1 == order.size() ? '\n' : ' ');
}
#endif
