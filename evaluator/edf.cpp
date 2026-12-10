#include <functional>
#include <iostream>
#include <numeric>
#include <queue>
#include <string>
#include <utility>
#include <vector>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    int n;
    long long initial, budget;
    if (!(std::cin >> n >> initial >> budget)) return 1;
    std::string unused;
    for (int i = 0; i < 4 * n + 2 * n * n; ++i) std::cin >> unused;
    int m;
    std::cin >> m;
    std::vector<std::vector<int>> successors(n);
    std::vector<int> indegree(n);
    for (int edge = 0; edge < m; ++edge) {
        int u, v;
        std::cin >> u >> v;
        successors[--u].push_back(--v);
        ++indegree[v];
    }
    std::vector<int> left(n), right(n);
    for (int i = 0; i < n; ++i) std::cin >> left[i] >> right[i];
    std::vector<int> topo;
    for (int i = 0; i < n; ++i)
        if (indegree[i] == 0) topo.push_back(i);
    for (std::size_t k = 0; k < topo.size(); ++k) {
        const int u = topo[k];
        for (int v : successors[u]) {
            left[v] = std::max(left[v], left[u] + 1);
            if (--indegree[v] == 0) topo.push_back(v);
        }
    }
    for (auto it = topo.rbegin(); it != topo.rend(); ++it)
        for (int v : successors[*it]) right[*it] = std::min(right[*it], right[v] - 1);
    std::vector<std::vector<int>> released(n + 1);
    for (int i = 0; i < n; ++i) {
        if (left[i] > right[i]) return 1;
        released[left[i]].push_back(i);
    }
    using Deadline = std::pair<int, int>;
    std::priority_queue<Deadline, std::vector<Deadline>, std::greater<Deadline>> ready;
    for (int k = 1; k <= n; ++k) {
        for (int i : released[k]) ready.emplace(right[i], i);
        if (ready.empty() || ready.top().first < k) return 1;
        std::cout << ready.top().second + 1 << (k == n ? '\n' : ' ');
        ready.pop();
    }
}
