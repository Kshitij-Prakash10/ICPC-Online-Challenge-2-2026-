#include <algorithm>
#include <array>
#include <chrono>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

using i64 = long long;
using Clock = std::chrono::steady_clock;
constexpr int maxAgents = 500;
constexpr int maxBlock = 4;
constexpr int neighborCount = 12;
#ifndef SEARCH_SECONDS
#define SEARCH_SECONDS 4.4
#endif

class Input {
    char buffer[1 << 16];
    int position = 0, size = 0;
    int get() {
        if (position == size) {
            size = std::fread(buffer, 1, sizeof(buffer), stdin);
            position = 0;
            if (!size) return EOF;
        }
        return buffer[position++];
    }
public:
    i64 number(bool decimal = false) {
        int c;
        do { c = get(); } while (c != EOF && c <= ' ');
        i64 result = 0;
        while (c >= '0' && c <= '9') {
            result = result * 10 + c - '0';
            c = get();
        }
        if (!decimal) return result;
        result *= 1000;
        if (c == '.') {
            int place = 100;
            for (c = get(); c >= '0' && c <= '9'; c = get()) {
                result += place * (c - '0');
                place /= 10;
            }
        }
        return result;
    }
};

struct Totals {
    i64 cost = 0;
    int gain = 0, risk = 0;
};

struct Move {
    int start = 0, length = 0, destination = 0;
    Totals delta;
};

class Solver {
    const Clock::time_point deadline;
    int n = 0, quality = 0;
    i64 budget = 0, initial = 0;
    std::vector<i64> output, price, outputPrice;
    std::vector<int> gain, risk, earliest, latest;
    std::vector<std::vector<int>> next, previous;
    std::vector<int> topological;
    std::vector<int> incumbent, cheapest;
    Totals best, cheap;
    std::mt19937 rng{228104};

    std::vector<int> order, position, firstSuccessor, lastPredecessor;
    std::vector<i64> outputSum, priceSum;
    std::array<std::vector<int>, 2 * maxBlock + 1> windowBad;
    std::vector<std::vector<int>> incoming, outgoing;
    int rankedQuality = -1;
    Totals current;

    int arc(int x, int y) const { return x * n + y; }
    bool expired() const { return Clock::now() >= deadline; }

    bool evaluate(const std::vector<int>& p, Totals& value) const {
        if (static_cast<int>(p.size()) != n) return false;
        std::vector<int> where(n, -1);
        i64 context = initial;
        value = {};
        for (int k = 0; k < n; ++k) {
            int x = p[k];
            if (x < 0 || x >= n || where[x] >= 0 || k < earliest[x] || k > latest[x]) return false;
            where[x] = k;
            value.cost += price[x] * context + outputPrice[x] * output[x];
            context += output[x];
            if (k > 0) {
                int edge = arc(p[k - 1], x);
                value.gain += gain[edge];
                value.risk += risk[edge];
            }
        }
        for (int x = 0; x < n; ++x)
            for (int y : next[x])
                if (where[x] >= where[y]) return false;
        return true;
    }

    double logScore(const Totals& value) const {
        if (quality + value.gain == 0) return -std::numeric_limits<double>::infinity();
        return std::log(static_cast<double>(quality + value.gain))
            - static_cast<double>(value.cost) / budget - 0.000002 * value.risk;
    }

    bool better(const Totals& a, const Totals& b) const {
        double as = logScore(a), bs = logScore(b);
        return as > bs || (as == bs && a.cost < b.cost);
    }

    void save(const std::vector<int>& p) {
        Totals v;
        if (!evaluate(p, v)) return;
        if (cheapest.empty() || v.cost < cheap.cost) {
            cheapest = p;
            cheap = v;
        }
        if (v.cost <= budget && (incumbent.empty() || better(v, best))) {
            incumbent = p;
            best = v;
        }
    }

    std::vector<int> construct(int mode) {
        std::vector<int> result, indegree(n), deadlines(n), randomKey(n);
        std::vector<bool> used(n);
        for (int x = 0; x < n; ++x) {
            indegree[x] = previous[x].size();
            ++deadlines[latest[x]];
            randomKey[x] = static_cast<int>(rng() & 0x7fffffff);
        }
        const double gainDenominator = std::max(100000, quality + n * 45000);
        for (int k = 0; k < n; ++k) {
            int count = 0, lastAllowed = n - 1;
            for (int d = k; d < n; ++d) {
                count += deadlines[d];
                if (count == d - k + 1) {
                    lastAllowed = d;
                    break;
                }
            }
            int selected = -1;
            double bestKey = -std::numeric_limits<double>::infinity();
            for (int x = 0; x < n; ++x) {
                if (used[x] || indegree[x] || k < earliest[x] || k > latest[x] || latest[x] > lastAllowed) continue;
                double key = 0;
                if (mode >= 2) {
                    key = -0.00002 * static_cast<double>(output[x]) / price[x];
                    if (k > 0) {
                        int edge = arc(result.back(), x);
                        key += gain[edge] / gainDenominator - 0.000002 * risk[edge];
                    }
                    if (mode > 2) key += 0.006 * randomKey[x] / 2147483647.0;
                }
                bool prefer = selected < 0;
                if (selected >= 0) {
                    if (mode == 0) prefer = latest[x] < latest[selected];
                    else if (mode == 1) {
                        i64 a = output[x] * price[selected], b = output[selected] * price[x];
                        prefer = a < b || (a == b && latest[x] < latest[selected]);
                    } else prefer = key > bestKey;
                }
                if (prefer) {
                    selected = x;
                    bestKey = key;
                }
            }
            if (selected < 0) return {};
            used[selected] = true;
            --deadlines[latest[selected]];
            for (int y : next[selected]) --indegree[y];
            result.push_back(selected);
        }
        return result;
    }

    void load(const std::vector<int>& seed) {
        order = seed;
        evaluate(order, current);
        for (int k = 0; k < n; ++k) position[order[k]] = k;
        for (int k = 0; k < n; ++k) {
            int x = order[k];
            outputSum[k + 1] = outputSum[k] + output[x];
            priceSum[k + 1] = priceSum[k] + price[x];
            for (int shift = -maxBlock; shift <= maxBlock; ++shift) {
                auto& prefix = windowBad[shift + maxBlock];
                prefix[k + 1] = prefix[k] + (k + shift < earliest[x] || k + shift > latest[x]);
            }
            firstSuccessor[x] = n;
            lastPredecessor[x] = -1;
            for (int y : next[x]) firstSuccessor[x] = std::min(firstSuccessor[x], position[y]);
            for (int y : previous[x]) lastPredecessor[x] = std::max(lastPredecessor[x], position[y]);
        }
    }

    bool propose(int a, int length, int b, Move& move) const {
        if (b < 0 || b + length > n || a == b) return false;
        int e = a + length;
        int left = std::min(a, b), mid = b < a ? a : e;
        int right = b < a ? e : b + length;
        int middleStart = b < a ? b : e;
        int middleEnd = b < a ? a : right;
        int shift = b < a ? length : -length;
        const auto& bad = windowBad[shift + maxBlock];
        if (bad[middleEnd] != bad[middleStart]) return false;
        for (int k = a; k < e; ++k) {
            int x = order[k], destination = k + b - a;
            if (destination < earliest[x] || destination > latest[x]) return false;
            if (b < a && lastPredecessor[x] >= b) {
                if (lastPredecessor[x] < a) return false;
                // The nearest predecessor is internal, so check for another in the crossed segment.
                for (int y : previous[x])
                    if (position[y] >= b && position[y] < a) return false;
            }
            if (b > a && firstSuccessor[x] < right) {
                if (firstSuccessor[x] >= e) return false;
                for (int y : next[x])
                    if (position[y] >= e && position[y] < right) return false;
            }
        }
        i64 oLeft = outputSum[mid] - outputSum[left], oRight = outputSum[right] - outputSum[mid];
        i64 wLeft = priceSum[mid] - priceSum[left], wRight = priceSum[right] - priceSum[mid];
        move = {a, length, b, {oRight * wLeft - oLeft * wRight, 0, 0}};
        auto edgeChange = [&](int i, int j, int sign) {
            if (i < 0 || j >= n) return;
            int edge = arc(order[i], order[j]);
            move.delta.gain += sign * gain[edge];
            move.delta.risk += sign * risk[edge];
        };
        edgeChange(left - 1, left, -1);
        edgeChange(mid - 1, mid, -1);
        edgeChange(right - 1, right, -1);
        edgeChange(left - 1, mid, 1);
        edgeChange(right - 1, left, 1);
        edgeChange(mid - 1, right, 1);
        return true;
    }

    void apply(const Move& m) {
        if (m.destination < m.start) {
            std::rotate(order.begin() + m.destination, order.begin() + m.start,
                        order.begin() + m.start + m.length);
        } else {
            std::rotate(order.begin() + m.start, order.begin() + m.start + m.length,
                        order.begin() + m.destination + m.length);
        }
        load(order);
        save(order);
    }

    void refreshLists() {
        int h = quality + current.gain;
        if (rankedQuality == h || (rankedQuality > 0 && h > 0 && std::abs(h - rankedQuality) * 8 < rankedQuality)) return;
        rankedQuality = h;
        for (int x = 0; x < n; ++x) {
            auto fill = [&](std::vector<int>& list, bool isIncoming) {
                list.resize(n);
                std::iota(list.begin(), list.end(), 0);
                auto weight = [&](int y) {
                    if (x == y) return std::numeric_limits<double>::lowest();
                    int edge = isIncoming ? arc(y, x) : arc(x, y);
                    return static_cast<double>(gain[edge]) - 0.000002 * h * risk[edge];
                };
                int limit = std::min(n - 1, neighborCount);
                std::partial_sort(list.begin(), list.begin() + limit, list.end(), [&](int y, int z) {
                    double wy = weight(y), wz = weight(z);
                    return wy > wz || (wy == wz && y < z);
                });
                list.resize(limit);
            };
            fill(incoming[x], true);
            fill(outgoing[x], false);
        }
    }

    bool improve(bool costOnly, bool candidateOnly, int maximumLength) {
        Move selected;
        Totals top = current;
        double topDelta = 0;
        bool found = false;
        int h = quality + current.gain;
        auto test = [&](int a, int length, int b) {
            Move m;
            if (!propose(a, length, b, m)) return;
            Totals v{current.cost + m.delta.cost, current.gain + m.delta.gain, current.risk + m.delta.risk};
            if (costOnly) {
                if (v.cost >= top.cost) return;
            } else {
                if (v.cost > budget) return;
                if (h > 0) {
                    if (quality + v.gain <= 0) return;
                    double delta = std::log1p(static_cast<double>(m.delta.gain) / h)
                        - static_cast<double>(m.delta.cost) / budget - 0.000002 * m.delta.risk;
                    if (delta <= topDelta) return;
                    topDelta = delta;
                } else if (!better(v, top)) return;
            }
            selected = m;
            top = v;
            found = true;
        };
        for (int a = 0; a < n && !expired(); ++a) {
            for (int length = 1; length <= maximumLength && a + length <= n; ++length) {
                if (candidateOnly) {
                    for (int x : incoming[order[a]]) {
                        int p = position[x];
                        if (p < a || p >= a + length) test(a, length, p < a ? p + 1 : p - length + 1);
                    }
                    for (int x : outgoing[order[a + length - 1]]) {
                        int p = position[x];
                        if (p < a || p >= a + length) test(a, length, p < a ? p : p - length);
                    }
                } else {
                    for (int b = 0; b + length <= n; ++b) test(a, length, b);
                }
            }
        }
        if (found) apply(selected);
        return found;
    }

    void perturb(bool costOnly, int count) {
        for (int attempts = 0; attempts < 180 && count && !expired(); ++attempts) {
            int length = 1 + rng() % std::min(n, maxBlock);
            int a = rng() % (n - length + 1);
            int b = rng() % (n - length + 1);
            Move m;
            if (propose(a, length, b, m) && (costOnly || current.cost + m.delta.cost <= budget)) {
                apply(m);
                --count;
            }
        }
    }

public:
    explicit Solver(Clock::time_point start) :
        deadline(start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(SEARCH_SECONDS))) {}

    void read(Input& in) {
        n = in.number();
        initial = in.number();
        budget = in.number();
        output.resize(n); price.resize(n); outputPrice.resize(n);
        gain.resize(n * n); risk.resize(n * n);
        earliest.resize(n); latest.resize(n);
        next.resize(n); previous.resize(n);
        position.resize(n); firstSuccessor.resize(n); lastPredecessor.resize(n);
        outputSum.resize(n + 1); priceSum.resize(n + 1);
        for (auto& prefix : windowBad) prefix.resize(n + 1);
        incoming.resize(n); outgoing.resize(n);
        for (int x = 0; x < n; ++x) {
            quality += in.number(true);
            output[x] = in.number(); price[x] = in.number(); outputPrice[x] = in.number();
        }
        for (int& v : gain) v = in.number(true);
        for (int& v : risk) v = in.number(true);
        int edges = in.number();
        for (int e = 0; e < edges; ++e) {
            int a = in.number() - 1, b = in.number() - 1;
            next[a].push_back(b);
            previous[b].push_back(a);
        }
        std::vector<int> indegree(n);
        for (int x = 0; x < n; ++x) {
            earliest[x] = in.number() - 1;
            latest[x] = in.number() - 1;
            indegree[x] = previous[x].size();
            if (!indegree[x]) topological.push_back(x);
        }
        for (int k = 0; k < n; ++k) {
            int x = topological[k];
            for (int y : next[x]) {
                earliest[y] = std::max(earliest[y], earliest[x] + 1);
                if (--indegree[y] == 0) topological.push_back(y);
            }
        }
        for (int k = n - 1; k >= 0; --k) {
            int x = topological[k];
            for (int y : next[x]) latest[x] = std::min(latest[x], latest[y] - 1);
        }
    }

#ifdef TEST_MOVES
    void testMoves() {
        load(construct(0));
        int proposals = 0;
        for (int a = 0; a < n; ++a)
            for (int length = 1; length <= maxBlock && a + length <= n; ++length)
                for (int b = 0; b + length <= n; ++b) {
                    if (a == b) continue;
                    std::vector<int> p = order;
                    if (b < a) std::rotate(p.begin() + b, p.begin() + a, p.begin() + a + length);
                    else std::rotate(p.begin() + a, p.begin() + a + length, p.begin() + b + length);
                    Totals recomputed;
                    Move m;
                    bool legal = propose(a, length, b, m);
                    assert(evaluate(p, recomputed) == legal);
                    if (legal) {
                        assert(recomputed.cost == current.cost + m.delta.cost);
                        assert(recomputed.gain == current.gain + m.delta.gain);
                        assert(recomputed.risk == current.risk + m.delta.risk);
                    }
                    ++proposals;
                }
        std::fprintf(stderr, "%d\n", proposals);
    }
#endif

    std::vector<int> solve() {
        if (n == 1) return {0};
        if (n <= 9) {
            std::vector<int> p(n);
            std::iota(p.begin(), p.end(), 0);
            do { save(p); } while (std::next_permutation(p.begin(), p.end()) && !expired());
            if (!incumbent.empty()) return incumbent;
        }
        save(construct(0));
        save(construct(1));
        std::vector<int> smith(n);
        std::iota(smith.begin(), smith.end(), 0);
        std::stable_sort(smith.begin(), smith.end(), [&](int x, int y) {
            return output[x] * price[y] < output[y] * price[x];
        });
        save(smith);
#ifndef UNRESTRICTED_BASELINE
        save(construct(2));
#endif
        if (cheapest.empty()) return smith;
        for (int round = 0; incumbent.empty() && !expired(); ++round) {
            std::vector<int> alternative = round > 0 && round % 3 == 0 ? construct(3) : cheapest;
            Totals value;
            load(evaluate(alternative, value) ? alternative : cheapest);
            if (round > 0) perturb(true, 2 + round % 5);
            while (incumbent.empty() && !expired() && improve(true, false, maxBlock)) {}
        }
        if (incumbent.empty()) return cheapest;
        if (expired()) return incumbent;
        load(incumbent);
        for (int round = 0; round < 2000 && !expired(); ++round) {
            if (round > 0) {
                load(incumbent);
                perturb(false, 2 + round % 6);
            }
#ifndef UNRESTRICTED_BASELINE
            for (int step = 0; step < 28 && !expired(); ++step) {
                refreshLists();
                if (!improve(false, true, maxBlock)) break;
            }
#endif
            for (int step = 0; step < 22 && !expired(); ++step) {
                if (!improve(false, false, 1) && !improve(false, false, maxBlock)) break;
            }
        }
        return incumbent;
    }
};

int main() {
    const auto start = Clock::now();
    Input in;
    Solver solver(start);
    solver.read(in);
#ifdef TEST_MOVES
    solver.testMoves();
#endif
    const auto order = solver.solve();
    for (int k = 0; k < static_cast<int>(order.size()); ++k)
        std::printf("%d%c", order[k] + 1, k + 1 == static_cast<int>(order.size()) ? '\n' : ' ');
}
