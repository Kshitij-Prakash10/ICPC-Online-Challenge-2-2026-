# ICPC Online Challenge 2 (2026) — Problem A: openJiuwen AI Workflow Optimization

The [directed-path solver](solver-path/main.cpp) and [exact-window solver](solver-exact/main.cpp) are standalone C++17 candidates. Build and compare them using the [evaluator](evaluator/README.md) and the [recorded holdout results](evaluator/agents-456-holdout.json).

> **Quick Links**
> - [Problem Statement](#1-problem-statement)
> - [Examples & Walkthrough](#2-examples--walkthrough)
> - [Deep Mathematical Review & Detailed Explanation](#3-deep-mathematical-review--detailed-explanation)
> - [Algorithmic Roadmap & Solution Architecture](#4-algorithmic-roadmap--solution-architecture)
> - [Critical Engineering & Numerical Pitfalls](#5-critical-engineering--numerical-pitfalls)
> - [Local Scorer Review & Usage Guide (`SCORER_README.md`)](./SCORER_README.md)

---

## 1. Problem Statement

*This is an optimization problem. Any valid execution order is accepted; approximate solutions are expected, and no proof of optimality is required.*

### Background
**openJiuwen** is a large language model (LLM) agent platform that can combine several specialized agents, such as planners, retrievers, coders, reasoners, reviewers, and judges. For one user request, the platform must execute every available agent **exactly once**. Different execution orders change the information flow, token cost, collaboration gain, and risk. Your task is to choose an execution order that maximizes the score while satisfying all constraints.

### Problem Description
There are $N$ agents, indexed from $1$ to $N$. For each agent $i$, the input gives:
- Capability score $Q_i$
- Output length $O_i$
- Input-token price $p^{\text{in}}_i$
- Output-token price $p^{\text{out}}_i$

An execution order is a permutation $\pi = (\pi_1, \pi_2, \dots, \pi_N)$, where $\pi_k$ is the agent executed at position $k$. Let $\text{pos}(i)$ denote the unique position of agent $i$ in this permutation.

For each ordered pair of distinct agents $(i, j)$, $S_{i,j}$ is the **collaboration gain** and $R_{i,j}$ is the **error-propagation risk** when agent $j$ is executed *immediately after* agent $i$. Only consecutive agents in $\pi$ contribute these values.

The execution order is evaluated according to the following rules:

1. **Token Propagation:** The original request contains $L_0$ tokens. The agent at position $k$ receives the original request and the outputs of all earlier agents:

$$T_k = L_0 + \sum_{h=1}^{k-1} O_{\pi_h}$$

2. **Token Cost:** Executing agent $\pi_k$ costs:

$$\text{Cost}_k = p^{\text{in}}_{\pi_k} T_k + p^{\text{out}}_{\pi_k} O_{\pi_k}$$

The total token cost is $\text{Cost} = \sum_{k=1}^{N} \text{Cost}_k$.

3. **Precedence Constraints:** Each given constraint $u \to v$ requires $\text{pos}(u) < \text{pos}(v)$.
4. **Position Intervals:** Every agent $i$ has an allowed interval $[l_i, r_i]$ and must satisfy $l_i \le \text{pos}(i) \le r_i$.
5. **Token-Cost Budget:** A valid execution order must satisfy $\text{Cost} \le B$.

Every agent must appear **exactly once**. An output that violates the permutation, precedence, position-interval, or budget requirement is **invalid** (0 points).

---

### Input Format
The input contains one problem instance:

1. **Header:** Three integers $N$, $L_0$, and $B$ ($1 \le N \le 500$, $1 \le L_0 \le 200\,000$, $1 \le B \le 10^{15}$): the number of agents, the original request length, and the token-cost budget.
2. **Agent Parameters ($N$ lines):** Line $i$ describes agent $i$ ($1 \le i \le N$) with $Q_i$, $O_i$, $p^{\text{in}}_i$, and $p^{\text{out}}_i$:
   - $Q_i \in [0, 100]$ (real): capability score
   - $O_i \in [0, 50\,000]$ (integer): output length
   - $p^{\text{in}}_i \in [1, 10\,000]$ (integer): cost per input token
   - $p^{\text{out}}_i \in [1, 10\,000]$ (integer): cost per output token
3. **Collaboration Matrix $S$ ($N$ lines):** Line $i$ contains $S_{i,1}, S_{i,2}, \dots, S_{i,N}$ ($0 \le S_{i,j} \le 100$, guaranteed $S_{i,i} = 0$).
4. **Risk Matrix $R$ ($N$ lines):** Line $i$ contains $R_{i,1}, R_{i,2}, \dots, R_{i,N}$ ($0 \le R_{i,j} \le 1$, guaranteed $R_{i,i} = 0$). Both $S$ and $R$ are directed and need not be symmetric.
5. **Real Number Token Format:** Every real number ($Q_i$, $S_{i,j}$, $R_{i,j}$) has:
   - 1 to 3 digits before an optional decimal point;
   - If the decimal point is present, 1 to 3 digits after it;
   - No leading sign or exponent (`0`, `12.5`, `100.000` are valid; `.5`, `5.`, `+5`, `1e-3`, `NaN`, `inf` are invalid).
6. **Precedence Graph:** An integer $M$ ($0 \le M \le 5000$), followed by $M$ lines each containing two integers $u$ and $v$ ($1 \le u, v \le N$, $u \neq v$) for constraint $u \to v$. The precedence graph is acyclic (a DAG) with distinct directed edges.
7. **Position Intervals ($N$ lines):** Line $i$ contains two integers $l_i$ and $r_i$ ($1 \le l_i \le r_i \le N$), restricting agent $i$ to $l_i \le \text{pos}(i) \le r_i$.

*Notes on Parsing & Existence:*
- Input tokens are separated by ASCII whitespace (spaces, tabs, or line breaks); **parsers must not rely on displayed line breaks**.
- At maximum size ($N = 500$), matrices $S$ and $R$ contain $500\,000$ real-valued entries, so buffered input is recommended.
- **Existence Guarantee:** At least one execution order satisfies all precedence constraints, all position intervals, and the token-cost budget.

---

### Output Format
Print exactly $N$ conventional decimal integers $\pi_1, \pi_2, \dots, \pi_N$, separated by spaces or line breaks, where $\pi_k$ is the agent executed at position $k$.
- Every integer from $1$ to $N$ must appear exactly once and satisfy all constraints.
- Leading zeros are permitted, up to at most 10 digits per token, with **no sign** (`+` or `-`).
- **Do not print the score or any extra output** to `stdout`.

---

### Scoring & Contest Evaluation
For a valid execution order $\pi$, define:
- $Q = \sum_{i=1}^{N} Q_i$ *(constant across all permutations)*
- $G = \sum_{k=1}^{N-1} S_{\pi_k, \pi_{k+1}}$ *(adjacent collaboration gain)*
- $E = \sum_{k=1}^{N-1} R_{\pi_k, \pi_{k+1}}$ *(adjacent cumulative error risk)*
- $\text{Cost} = \sum_{k=1}^{N} \left(p^{\text{in}}_{\pi_k} T_k + p^{\text{out}}_{\pi_k} O_{\pi_k}\right)$
- $U = Q + 100(N - 1)$ *(upper bound on $Q + G$)*

If $U > 0$, the test score is:

$$\text{Points} = 100 \cdot \frac{Q + G}{U} \cdot e^{-\text{Cost}/B} \cdot e^{-0.002 E}$$

- Every valid output scores in $[0, 100]$, computed directly from the instance without jury normalization.
- If $U = 0$ (equivalently $N = 1$ and $Q_1 = 0$), the quality factor $\frac{Q+G}{U}$ is defined to be $1$.
- An order with $\text{Cost} = B$ receives cost factor $e^{-1} \approx 0.36788$ rather than $0$; an order with $\text{Cost} > B$ is **invalid** and receives $0$ points.
- On the largest tests ($N = 500$), cumulative risk $E$ can reach $499$, yielding $e^{-0.002 \cdot 499} \approx e^{-1}$, making risk comparable in magnitude to collaboration gain and token cost.
- **Testsets & Submission Rule:**
  - Preliminary testset: **25 tests**.
  - Final testset: **100 tests** (every preliminary test has 4 final siblings with the same $N$ and generator family, using disjoint fresh seeds).
  - Each test is judged independently (TLE/RE/MLE/invalid on one test gives 0 on that test only).
  - **Only the last submission with a positive total score ($> 0$ points) is used for system testing.**

---

## 2. Examples & Walkthrough

### Example 1
**Input:**
```text
4 10 150
20.0 4 1 2
18.0 2 3 1
25.0 6 2 1
15.0 1 1 1
0 3 15 2
8 0 7 1
4 5 0 12
1 1 1 0
0 0.08 0.04 0.10
0.03 0 0.06 0.09
0.07 0.05 0 0.02
0.10 0.10 0.10 0
2
1 3
3 4
1 3
1 2
2 3
4 4
```
**Output:**
```text
2 1 3 4
```
**Explanation:**
- Positions: $\text{pos}(2)=1 \in [1,2]$, $\text{pos}(1)=2 \in [1,3]$, $\text{pos}(3)=3 \in [2,3]$, $\text{pos}(4)=4 \in [4,4]$.
- Precedences: $1 \to 3$ ($2 < 3$) and $3 \to 4$ ($3 < 4$) hold.
- Context lengths $T_k$: $T_1 = 10$, $T_2 = 10 + 2 = 12$, $T_3 = 12 + 4 = 16$, $T_4 = 16 + 6 = 22$.
- Individual costs:
  - Pos 1 (Agent 2): $3 \cdot 10 + 1 \cdot 2 = 32$
  - Pos 2 (Agent 1): $1 \cdot 12 + 2 \cdot 4 = 20$
  - Pos 3 (Agent 3): $2 \cdot 16 + 1 \cdot 6 = 38$
  - Pos 4 (Agent 4): $1 \cdot 22 + 1 \cdot 1 = 23$
  - Total $\text{Cost} = 113 \le 150$.
- $Q = 78$, $U = 78 + 100(3) = 378$, $G = S_{2,1} + S_{1,3} + S_{3,4} = 8 + 15 + 12 = 35$, $E = R_{2,1} + R_{1,3} + R_{3,4} = 0.03 + 0.04 + 0.02 = 0.09$.
- $\text{Points} = 100 \cdot \frac{113}{378} \cdot e^{-113/150} \cdot e^{-0.002 \cdot 0.09} \approx 14.0714859355$.

### Example 2
**Input:**
```text
3 1 302
1 100 1 1
0 0 100 1
0 0 100 1
0 0 0
0 0 0
0 0 0
0 0 0
0 0 0
0 0 0
0
1 3
1 3
1 3
```
**Output:**
```text
2 3 1
```
**Explanation:**
- There are no precedence edges and all intervals are $[1, 3]$, yet **budget $B = 302$ acts as an implicit ordering constraint**.
- Agent 1 outputs $O_1 = 100$ tokens while Agents 2 and 3 charge $p^{\text{in}} = 100$ per input token.
- Placing Agent 1 last (`2 3 1` or `3 2 1`) gives costs $100 + 100 + (1 \cdot 1 + 1 \cdot 100) = 301 \le 302$ ($\text{Points} \approx 0.1836316438$).
- Placing Agent 1 in position 1 or 2 adds at least $100 \times 100 = 10\,000$ to the cost, exceeding $B = 302$ and scoring $0$.

---

## 3. Deep Mathematical Review & Detailed Explanation

### 3.1 What Combinatorial Problem Is This Under the Hood?
This problem is a hybrid of **three classic NP-hard optimization problems** coupled on a single permutation $\pi$:

| Component | Mathematical Form | Classic Equivalent |
| :--- | :--- | :--- |
| **Hard Structural Feasibility** | $u \to v \implies \text{pos}(u) < \text{pos}(v)$ and $l_i \le \text{pos}(i) \le r_i$ | Single-Machine Unit-Time Scheduling with Release Dates, Deadlines & Precedences ($1 \mid \text{prec}, r_j, d_j, p_j=1 \mid -$) |
| **Token Cost & Budget** | $\sum_{h < k} O_{\pi_h} p^{\text{in}}_{\pi_k} \le B - \text{Cost}_{\text{fixed}}$ | Single-Machine Weighted Completion Time ($1 \parallel \sum w_j C_j$) / Linear Ordering Problem (LOP) |
| **Collaboration & Risk** | $\sum_{k=1}^{N-1} S_{\pi_k, \pi_{k+1}}$ and $\sum_{k=1}^{N-1} R_{\pi_k, \pi_{k+1}}$ | Asymmetric Traveling Salesperson Path (ATSP / Hamiltonian Path) |

---

### 3.2 Exact Cost Decomposition & Smith's Rule
Expanding $\text{Cost}(\pi)$ separates into a **permutation-invariant base cost** plus a **pairwise precedence cost**:

$$\text{Cost}(\pi) = \underbrace{\sum_{i=1}^{N} \left( p^{\text{in}}_i L_0 + p^{\text{out}}_i O_i \right)}_{\text{Cost}_{\text{fixed}} \text{ (constant)}} + \underbrace{\sum_{1 \le h < k \le N} O_{\pi_h} \cdot p^{\text{in}}_{\pi_k}}_{\text{Cost}_{\text{var}}(\pi)}$$

**Key Takeaways:**
1. Every pair $(i, j)$ where $i$ executes *anywhere* before $j$ adds $O_i \cdot p^{\text{in}}_j$ to total cost.
2. Swapping two adjacent agents $x = \pi_k$ and $y = \pi_{k+1}$ changes total cost by **only**:

$$\Delta \text{Cost} = O_y p^{\text{in}}_x - O_x p^{\text{in}}_y$$

3. **Smith's Ratio ($O_i / p^{\text{in}}_i$):** Without constraints or $S/R$ matrices, $\text{Cost}(\pi)$ is globally minimized by sorting agents in ascending order of $\frac{O_i}{p^{\text{in}}_i}$:
   - **Small $O_i$, large $p^{\text{in}}_i$ $\implies$ run early** (reads a short context while adding almost nothing for successors).
   - **Large $O_i$, small $p^{\text{in}}_i$ $\implies$ run late** (avoids inflating the context window of expensive readers).

---

### 3.3 Additive Log-Score Transformation & Marginal Trade-Offs
For any feasible permutation ($\text{Cost} \le B$ and $U > 0$), maximizing $\text{Points}(\pi)$ is strictly equivalent to maximizing $\ln(\text{Points}(\pi))$. Dropping additive constants ($\ln 100 - \ln U$), the exact objective is:

$$\mathcal{L}(\pi) = \ln\big(Q + G(\pi)\big) - \frac{\text{Cost}(\pi)}{B} - 0.002\,E(\pi)$$

For a local perturbation $(\Delta G, \Delta \text{Cost}, \Delta E)$ around current quality $Q + G$:

$$\Delta \mathcal{L} \approx \frac{\Delta G}{Q + G} - \frac{\Delta \text{Cost}}{B} - 0.002\,\Delta E$$

Notice how $\mathcal{L}(\pi)$ automatically adapts across the **three controlled test families** described in the problem statement:
1. **Cost-Dominated Family ($B$ close to minimum feasible cost):** $\frac{\Delta \text{Cost}}{B}$ dominates both feasibility and score; ordering behaves like constrained Smith's Rule scheduling.
2. **Collaboration-Dominated Family ($B \gg \text{Cost}$, rich $S_{i,j}$):** $\frac{\Delta G}{Q + G}$ dominates; solver chains high-$S_{i,j}$ directed edges (Max-ATSP).
3. **Risk-Dominated Family ($N \approx 500$, flat/small $S_{i,j}$, varied $R_{i,j} \in [0,1]$):** Avoiding high-risk transitions saves up to $e^{0.998} \approx 2.71\times$ in total score (Min-ATSP).

---

## 4. Algorithmic Roadmap & Solution Architecture

### Step 1: Bitset Transitive Closure & Garey–Johnson Interval Tightening
1. Compute the full transitive closure of the precedence DAG using `std::bitset<512> succ[512], pred[512]` in $O(N^3 / 64)$ time (~microseconds for $N \le 500$).
2. Tighten $[l_i, r_i]$ via **Garey & Johnson's (1976) exact unit-time scheduling propagation**:
   - **Forward pass (topological order):** For each agent $u$ and threshold $a \in [1, N]$, if $c > 0$ strict ancestors $p \in \text{pred}[u]$ satisfy $l_p \ge a$, they must occupy $c$ distinct positions in $[a, \text{pos}(u)-1]$, so $l_u \leftarrow \max(l_u, a + c)$.
   - **Backward pass (reverse topological order):** For each agent $u$ and deadline $d \in [1, N]$, if $c > 0$ strict descendants $v \in \text{succ}[u]$ satisfy $r_v \le d$, they must occupy $c$ distinct positions in $[\text{pos}(u)+1, d]$, so $r_u \leftarrow \min(r_u, d - c)$.
3. **Exact Polynomial Feasibility Property:** Once deadlines $r_u$ are tightened via Garey–Johnson propagation, **Earliest Deadline First (EDF)**—stepping $k = 1 \dots N$ and selecting among ready agents ($\text{indeg}(i) = 0$ and $l_i \le k$) one with minimum $r_i$—is **100% guaranteed** to construct a valid topological permutation respecting all $[l_i, r_i]$ in $O(N^2)$ time!

### Step 2: Phase 1 — Achieving Budget Feasibility ($\text{Cost} \le B$)
Because EDF ignores $\text{Cost}$, its initial order might violate $\text{Cost} \le B$ (as in Example 2). Use a two-step Phase 1:
1. **Slack-Aware Cost-Greedy EDF:** At position $k$, compute slack $s(d) = (d - k + 1) - |\{j \text{ unscheduled} : r_j \le d\}|$ for $d \ge k$. Any ready agent $i$ can be safely scheduled at $k$ if $r_i$ lies at or before the first deadline $d^*$ where $s(d^*) = 1$ (if no $s(d)=1$, *every* ready agent is safe!). Among all deadline-safe ready agents, pick the one minimizing Smith's ratio $O_i / p^{\text{in}}_i$ (with minor tie-breaking for $S_{\pi_{k-1}, i}$).
2. **Phase-1 Cost Simulated Annealing (Fallback):** If $\text{Cost}(\pi) > B$ after construction, run fast local search / SA minimizing $\text{Cost}(\pi)$ (subject only to precedence and $[l_i, r_i]$) until $\text{Cost}(\pi) \le B$.

### Step 3: Phase 2 — High-Speed Simulated Annealing on $\mathcal{L}(\pi)$
Once a valid permutation ($\text{Cost} \le B$) is found, optimize $\mathcal{L}(\pi)$ using a portfolio of **four $O(1)$-incremental neighborhood moves** (rejecting any move that violates precedence, $[l_i, r_i]$, or $\text{Cost} \le B$):

1. **Adjacent Swap (`swap(k, k+1)`):**
   - $O(1)$ check: `!succ[pi[k]][pi[k+1]] && k + 1 <= r[pi[k]] && k >= l[pi[k+1]]`.
   - $O(1)$ delta: $\Delta \text{Cost} = O_{\pi_{k+1}}p^{\text{in}}_{\pi_k} - O_{\pi_k}p^{\text{in}}_{\pi_{k+1}}$, plus 3 adjacent $(S, R)$ edge replacements.
2. **Incremental Relocate / Insertion (slide agent at `a` left or right to `b`):**
   - Slide $x = \pi_a$ step-by-step across $t = a+1, a+2, \dots \le r_x$. Stop immediately upon hitting any $y = \pi_t$ with `succ[x][y]` or $l_y == t$ (since $y$ shifts to $t-1$).
   - Accumulate $\Delta \text{Cost} \mathrel{+}= O_y p^{\text{in}}_x - O_x p^{\text{in}}_y$ in $O(1)$ per step—evaluating *all* valid insertion positions for agent $x$ in $< 500$ operations!
3. **Non-Adjacent 2-Swap (`swap(a, b)`):**
   - Bitset mask of intermediate agents $\pi_{a+1 \dots b-1}$ checks precedence in $O(N/64) \approx 8$ CPU instructions.
   - Prefix sums of $O$ and $p^{\text{in}}$ give $\Delta \text{Cost}$ in $O(1)$.
4. **Or-opt Block Shift (slide a contiguous chain of $2\text{--}4$ agents):**
   - **Essential for high-$S$ / low-$R$ instances:** Once SA discovers a high-gain chain $u \to v \to w$, single-agent moves break the internal high-$S$ edges. Sliding the block as a unit preserves internal $(S, R)$ links while optimizing $\text{Cost}$ and boundary connections!

---

## 5. Critical Engineering & Numerical Pitfalls

1. **Always Compute `Cost` in `int64_t` (`long long`), Never `double`:**
   - Maximum possible cost for $N=500$ is $\approx 1.26 \times 10^{14}$, well below `INT64_MAX` ($\approx 9.22 \times 10^{18}$), whereas 64-bit `double` (`53`-bit mantissa, exact up to $9 \times 10^{15}$) suffers precision drift during millions of incremental `+= / -=` updates and can misjudge tight budgets ($301 \le 302$).
2. **Use Fixed-Point `int64_t` (Scaled by $\times 1000$) for $Q_i$, $S_{i,j}$, and $R_{i,j}$:**
   - Every decimal in the input has at most 3 digits after `.`. Storing exact thousandths (`12.5` $\to$ `12500`) eliminates floating-point drift in $G(\pi)$ and $E(\pi)$ across tens of millions of SA moves.
3. **Use Fast Token-Based Buffered Input:**
   - $500\,000$ decimal tokens take ~200–350 ms with naive unbuffered `cin`, and line breaks are arbitrary. A custom `fread` token scanner parses the entire $N=500$ input in **< 15 ms**, freeing maximum wall-clock time for optimization.
4. **Guard the $U = 0$ Edge Case ($N = 1, Q_1 = 0$):**
   - When $N = 1$, output `1` immediately (avoiding $\ln(Q + G) = \ln(0)$ or division by $U = 0$).
5. **Zero Extra Output to `stdout`:**
   - The official scorer immediately marks your output invalid (`extra output token`, 0 points) if anything beyond the $N$ integers is printed to `stdout`. Send all diagnostics to `stderr`.