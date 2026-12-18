# Multi-Agent Collaboration Routing: solver specification and agent handoff

> **Status** · The [directed-path solver](solver-path/main.cpp), [exact-window solver](solver-exact/main.cpp) and [evaluator](evaluator/README.md) implement parts of this design. See the [paired results](evaluator/agents-456-holdout.json).
>
> **Related files:**
> - [`README.md`](./README.md): problem statement and the original analysis. Its §4 "slack-safe" rule is wrong; see §3.3 below.
> - [`SCORER_README.md`](./SCORER_README.md) and [`files/local_scorer.cpp`](./files/local_scorer.cpp): the official local reference scorer.
> - [`reports/ICPC agent ordering problem review.md`](./reports/ICPC%20agent%20ordering%20problem%20review.md) (and `.pdf`): the research report covering the maths, the literature and the audit of the repository.
>
> Design reviewed against commit `51efa035d9295ea81ec16e989ab616985beba902` and the official statement (Codeforces 2281A, **5 s / 256 MB per test**).

---

## 0. TL;DR for agents

1. Build **one C++17 anytime solver**: one instance on stdin, one permutation on stdout.
2. **Get a feasible order first, then raise the score:**
   - window propagation plus EDF gives a structurally valid order, in exact polynomial time;
   - Smith-guided construction, insertion moves and exact window DP bring the cost within budget;
   - insertion and block moves, then simulated annealing or ILS, maximise the **true log-score**.
3. **Keep the best fully re-verified permutation in its own storage.** Re-verify before printing. Count every invalid output, timeout or crash as **0 points**.
4. Start the timer before parsing and stop the search at **4.4 s**.
5. Merge only changes that win on a **held-out, equal-time benchmark** with zero invalid outputs.

Work packages A–D are in §6. Package A (parser and evaluator) comes first, because everything else tests against it.

---

## 1. Ground truth from the official statement

| Item | Value |
|---|---|
| Size | N ≤ 500, M ≤ 5000 DAG edges, L0 ≤ 2·10^5, B ≤ 10^15 |
| Agent data | Q ∈ [0,100] (≤ 3 decimals), O ∈ [0, 50 000], p_in, p_out ∈ [1, 10 000] |
| Matrices | S ∈ [0,100], R ∈ [0,1], directed, ≤ 3 decimals, diagonal 0 |
| Hard constraints | permutation; u→v ⇒ pos(u) < pos(v); l_i ≤ pos(i) ≤ r_i; Cost ≤ B |
| Score | Points = 100 · (Q+G)/U · e^(−Cost/B) · e^(−0.002E), with U = Q + 100(N−1); quality = 1 when U = 0 |
| Limits | 5 s and 256 MB per test |
| Tests | 25 preliminary, 100 final (4 siblings each). The finals include **controlled families where cost, gain and risk each matter**. |
| Output | N IDs separated by any ASCII whitespace; nothing else |
| Selection | Only the **last submission with a positive score** is system-tested |

Every test is capped at 100 points, so large-N tests carry no extra nominal weight. A valid order can still score 0 (U > 0 and Q+G = 0).

---

## 2. Mathematical model and invariants

These invariants are what reviewers check against.

### 2.1 Cost

Write w_i = p_in_i, o_i = O_i and C₀ = L0·Σw_i + Σ p_out_i·o_i. Then

```
Cost = C₀ + Σ_{i before j} o_i · w_j
```

This is single-machine weighted completion time plus a constant (Smith 1956, [doi](https://doi.org/10.1002/nav.3800030106)). The consequences:

- **Adjacent swap** x,y → y,x changes cost by `o_y·w_x − o_x·w_y`.
- **Block exchange** A M → M A changes cost by `O(M)·W(A) − O(A)·W(M)`, where O(·) and W(·) are sums over the block.
- **Smith/WSPT order** (ascending o/w) is the unconstrained minimum. Compare with integer cross-products and break ties by ID. Zero-output agents come first.
- With precedence the minimum-cost problem is strongly NP-hard (Lawler 1978; Lenstra & Rinnooy Kan 1978, [doi](https://doi.org/10.1287/opre.26.1.22)).
- L0 and p_out shift the constant only. They never change a move delta, but they eat budget headroom.
- **Worst case:** 500·2·10⁵·10⁴ + 500·5·10⁴·10⁴ + (500·499/2)·5·10⁴·10⁴ = **63 625 000 000 000**, so int64 is ample. Widen to int64 *before* multiplying.

### 2.2 Structural feasibility: windows, precedence and EDF

- Propagate along every edge u→v: `l_v ≥ l_u + 1` forward in topological order and `r_u ≤ r_v − 1` backward.
- **Addition from this review:** also apply the closure counts `l_v ≥ |anc(v)| + 1` and `r_u ≤ N − |desc(u)|`. They keep every solution and are stronger on wide DAGs.
- **EDF:** at slot k, the ready agents are those whose predecessors are all placed and whose l ≤ k. Place the one with the smallest propagated r, breaking ties by ID. Fail if the ready set is empty or r < k.
  - With propagated windows, EDF respects precedence and decides structural feasibility exactly. The exchange argument is in the design notes.
  - Runs in O(M + N log N).
- **Prefix oracle:** to test whether a fixed legal prefix can be completed, run the same EDF from the next slot on the remaining agents. Use it as the reference check for every constructive choice.
- **Closure:** use `bitset<512>` ancestor and descendant sets computed in topological order. They are used for bounds, move legality and arc filtering.

### 2.3 Saturated-slot filter (corrects README §4 Step 2)

At slot k, define `slack(d) = (d − k + 1) − #{remaining agents with r ≤ d}`.

- If any slack is negative, the prefix is dead.
- Let d* be the first d with slack(d) = 0. A candidate is admissible only if r ≤ d*.
- **Counterexample to the README rule:** windows [1,1] and [1,2] give slack 0 at d = 1, so only agent 1 may go first. The README's "first slack equal to one" threshold allows either.
- The filter is necessary but not sufficient once release times (l) interact. Use it as a cheap rejection and the EDF prefix oracle as the authority.

### 2.4 Admissible cost lower bound for prefixes

For every unordered pair, assign a base charge:

- `o_i·w_j` if i is forced before j;
- otherwise `min(o_i·w_j, o_j·w_i)`.

"Forced" means i is an ancestor of j. **Addition from this review:** it also holds when `r_i < l_j` (i must come first by windows alone), which strengthens the bound for free.

The root bound is `L = C₀ + Σ base`. Appending a ready agent x adds `rowDiff[x] = Σ_{y remaining} (o_x·w_y − base(x,y))`. After each append, subtract column x from every remaining row (O(N)).

- **L > B proves the branch dead.**
- At a complete permutation, L equals the exact cost.
- Store diff as an N×N int64 matrix (2 MB).

### 2.5 Exact score delta

With H = Q + G > 0 before and after a move:

```
Δ log Points = log1p(ΔG / H) − ΔC / B − 0.002 · ΔE
```

This is the single comparison unit for every move, cost-saving moves included.

- **Exchange rate:** at H = 50 000, one unit of risk is worth H·expm1(0.002) ≈ **100.1** units of gain. This is a local rate only.
- **H = 0 cases:** a move from H = 0 to H > 0 is +∞. A move from H > 0 to 0 is −∞. Between two zero-score states, explore neutrally using −ΔC/B − 0.002ΔE.
- **Scaling:** keep Q, S and R as exact **thousandths** in integers. Convert ΔE and ΔG back with the same scale on numerator and denominator.

### 2.6 Hardness and structure

- **Gain and risk:** these are a directed Hamiltonian-path objective, NP-hard by reduction from Hamiltonian path. With the DAG it becomes the Sequential Ordering Problem.
- **Cost:** every ordered pair contributes, whereas gain and risk only count adjacent pairs. No single static `S − λR` matrix captures the objective.
- **Addition from this review, legal arcs:** precompute which arcs i→j can be adjacent at all. An arc is illegal in any of these cases:
  - j is an ancestor of i;
  - some k is forced strictly between them (`desc(i) ∩ anc(j) ≠ ∅`);
  - the windows cannot be adjacent (`l_j > r_i + 1` or `l_i + 1 > r_j`).

  Use the result to filter neighbour lists and to tighten the assignment upper bound in §5.

---

## 3. Review of the design: what changed and why

| Item | Verdict |
|---|---|
| Propagated windows plus EDF as the structural oracle | **Adopt.** Add the closure-count tightening (§2.2). |
| README "slack = 1" safe rule | **Reject.** Fails on 2 agents; use §2.3. |
| Smith-guided construction plus cost repair | **Adopt with the admissible bound** (§2.4), several distinct prefixes, and window-forced orientations. |
| Exact log-score comparator; SA versus deterministic descent and ILS | **Adopt.** Temperatures and percentages are experiment settings, not facts. |
| "Never invalid" | Verification protects a *saved* incumbent but cannot create one. Track the "no incumbent" outcome explicitly. |
| Held–Karp up to 18–20 agents | **Narrowed.** Exact scalar subset DP for *minimum cost* only. Full-score DP needs Pareto labels (cost, gain, risk) per (set, last), and their number is data-dependent. Linearising log gain or Dinkelbach gives no exactness guarantee. |
| Sidney decomposition and SOP bounds | Use as heuristics and offline bounds only. The guarantees ignore windows, the budget and the score. |
| Timing | **Adopt:** start the timer before input, cut off the search at 4.4 s, then measure end-to-end runtime and tighten if the tail demands. |
| Codeforces 403 caveat in the design | **Superseded:** the user supplied the official statement in this conversation, confirming 5 s, 256 MB and the controlled families. Generator distributions and judge hardware remain unknown. |
| Insertion sweep wording | **Clarified** (§4 step 5). |

**Already verified before this review** (by the design's author, building blocks only):

- Propagated EDF agreed with exhaustive enumeration on 300 instances with 2–7 jobs.
- On 3,039 completable prefixes, the closure bound never exceeded the cheapest completion.
- Both sample scores (14.0714859355 and 0.1836316438) are reproduced by the scorer.

No end-to-end solver had been measured when this review was written. Measured solvers now exist: see `SOLVER_COMPARISON.md`, `solver-merged/RESULTS.md` and `reviews/`.

---

## 4. Implementation sequence

1. **Input, evaluator and timer.**
   - Read the whole of stdin with `fread`, tokenise on any whitespace, and parse reals into exact thousandths.
   - Store S and R as contiguous row-major `int32` arrays; store o, w, cost and the budget as `int64`.
   - **Independent evaluator**, O(N + M): checks the permutation, windows and precedence, computes cost *by streaming context in order* (never by the pair formula), and reports gain, risk and points.
   - If N = 1, print `1` immediately.
   - Output: N space-separated 1-based IDs and a newline.
2. **Early complete schedules.**
   - Run EDF and the global Smith order; validate both.
   - **Bounded greedy construction:** take ready, filter-passing candidates and choose the smallest `rowDiff`, then the earliest r, then ID, using the prefix oracle as the guard.
   - Variants: tie-breaks aware of gain and risk (`rowDiff/B − S[prev][x]/H + 0.002·R[prev][x]`), plus seeded random noise.
   - Keep **two records**: the cheapest structural schedule and the best budget-feasible one.
3. **Over-budget recovery** (only while no incumbent exists).
   - Alternate cost-only insertion and block descent with a **beam over prefixes**:
     - initial width 8, growing ×2, keeping the top 4 children per state;
     - prune on L > B and rank by L;
     - dedupe by Zobrist hash of the scheduled set, keeping the minimum L. This is valid **only for feasibility search**: future costs, windows and precedence depend only on the set.
   - Check the timer inside expansions.
   - Run the prefix oracle only on children that survive into the next beam.
4. **Exact window DP for cost.**
   - Take a contiguous window of b = 10–14 positions and fix the exterior; interaction with the exterior is constant.
   - Recurrence: `D[A ∪ {j}] = min(D[A] + w_j·O(A))`, subject to predecessor masks and **absolute-slot** windows.
   - Cost is O(b·2^b) time and O(2^b) memory.
   - The current order is always a candidate, so the result never worsens.
   - Slide over offsets 0 and b/2. The same DP certifies the minimum cost of tiny instances.
5. **Raise the true score** once feasible, under the hard budget.
   - Run best-improvement descent with order-preserving moves of a block of length 1–4 to every legal gap, then non-adjacent swaps.
   - **Sweep rules (clarified):** extend the crossed segment M one agent at a time.
     - *Stop* when a crossed agent has a precedence relation with the block (check closure bits), or when a shifted crossed agent leaves its window. Both are irreversible.
     - When a block member would pass its r (moving right) or its l (moving left), also stop.
     - A sweep yields every destination for one block in O(N).
   - **Edge delta:** compute it on the sequence *after* removing the block. Removal deletes (prev,a₀) and (a_end,next) and adds (prev,next). Insertion between c and d deletes (c,d) and adds (c,a₀) and (a_end,d). Missing endpoints count as 0. Computing this way avoids double-counting edges for adjacent moves.
   - Defer reversals: they recompute directed arcs and need checks for internal precedence.
6. **Diversify in the remaining time.**
   - Compare elapsed-time SA against seeded ILS (a few legal kicks, then descent).
   - **SA settings:**
     - Accept a worsening δ with probability exp(δ/T).
     - Calibrate m as the median |δ| of sampled feasible worsening moves, then set T₀ = m/ln 2 and T₁ = m/ln 100, with geometric cooling.
     - Too few samples means fall back to ILS.
   - Draw proposals from legal-arc neighbour lists ranked by `S/H − 0.002R`, and **also from unrestricted moves**, which are needed for cost-driven improvements.
   - Log, per operator: trials, valid proposals, improvements and time.
7. **Finish.**
   - Promote a new best only after full recomputation, and re-verify before printing.
   - If no incumbent exists near the cutoff, spend the remaining time on window DP over the cheapest structural order.
   - An over-budget fallback scores 0; record it locally as a **feasibility failure**, not a success.

---

## 5. Oracles, bounds and benchmarks

- **Brute-force oracle:** DFS on N ≤ 9 with pruning by precedence, windows and L > B; score the leaves with the independent evaluator.
- **Offline upper bound.** Add a dummy node to turn paths into cycles, and forbid self-arcs and illegal arcs (§2.6).
  - G_up = max-gain assignment and E_low = min-risk assignment.
  - Bound = `100·(Q+G_up)/U·exp(−L_root/B − 0.002·E_low)`. It is loose, because different orders attain different components.
  - **Coupled version:** for any h > 0, `log H ≤ log h + (H−h)/h`. Maximise Σ(S/h − 0.002R) by assignment and subtract L_root/B.
  - Report the bound separately from scores.
- **Regression fixtures:**
  - both samples (cost 113 → 14.0714859355; cost 301 → 0.1836316438);
  - budget edges C = B and C = B+1;
  - N = 1 with Q = 0 and with Q > 0;
  - zero quality with several agents, zero outputs, tied ratios;
  - sparse and dense DAGs, a unique legal schedule, mandatory first and last slots, strongly asymmetric arcs.
  - **Exhaustively** compare every move's predicted ΔC, ΔG, ΔE and legality against full recomputation, especially for touching endpoints, adjacent blocks and window boundaries.
- **Generators:**
  - Plant a permutation; add forward DAG edges and windows that contain the planted positions; set the budget ≥ the planted cost.
  - Families: cost-tight, gain-driven, risk-driven and mixed. Vary N, window width, DAG density and budget slack independently.
  - Separate "tight relative to the planted order" from "tight relative to the optimum" (certify the latter with DP or by bracketing).
- **Splits and metrics:**
  - Use fixed development seeds and a recorded **holdout of 50 seeds per family**; never tune on the holdout.
  - Per change, report: paired per-seed Δpoints, per-family totals, budget-feasible %, time to first feasible, p95 and maximum runtime, and peak memory.
  - Every output goes through `files/local_scorer.cpp`.
- **Promotion gate:**
  1. the local scorer agrees with the evaluator;
  2. zero invalid outputs, timeouts or memory failures on the release suite;
  3. a held-out improvement in total points at equal wall-clock time.

  Compare in this order: EDF → bounded construction plus repair → insertion → block moves → perturbation → SA.

---

## 6. Work packages

| Owner | Deliverable | Acceptance |
|---|---|---|
| **A: rules and oracle** | Parser, independent evaluator, scorer harness, brute-force DFS, fixtures | Matches both samples and every boundary fixture. Differential tests catch deliberately corrupted cost, adjacency or order. |
| **B: feasibility** | Tightened windows, closure, EDF, prefix oracle, incremental bound, constructions, beam, window DP | Matches exhaustive feasibility and minimum-cost answers on small N. The bound equals the exact cost at leaves and is never above the true minimum completion. Every reported seed verifies. |
| **C: neighbourhoods** | Insertion and block sweeps, swaps, edge deltas, legal-arc lists, kicks, SA/ILS | Every predicted delta and legality decision matches A's evaluator after rebuilding the order. Equal-time operator ablations are supplied. |
| **D: evaluation and integration** | Generators, holdout manifest, timing harness, incumbent lifecycle, final binary | Re-runs every candidate on identical instances. Publishes score, validity, time and memory by family. The selected binary's stdout passes the reference scorer. |

**Order of work:**

1. A freezes the instance representation and the evaluator.
2. B and C then work in parallel against immutable instances and plain permutation arrays.
3. D freezes the benchmark and measures the deterministic baseline (EDF plus repair plus descent) *before* any stochastic tuning.

**Suggested layout:**

```
solver/main.cpp        contest binary (stdin → stdout)
tools/gen.py           planted generators per family
tools/brute.py         exhaustive oracle, N ≤ 9
tools/bench.py         runs solver + local_scorer, aggregates metrics
tests/                 samples and fixtures (instance, expected points)
```

Only `solver/main.cpp` is submitted. Harnesses and diagnostics stay outside the submission.

---

## 7. Open questions for agents to resolve with data

- **Budget distribution:** how tight are real budgets compared with the cheapest structural order? This decides how much time Phase 3 deserves.
- **SA versus ILS:** whether SA beats ILS at equal time on the gain-driven and risk-driven families.
- **Block length:** whether block moves of length > 4 or reversals pay for their cost.
- **Window size:** the best window-DP width b, trading 10–14 against time.
- **Judge timing:** whether the judge counts CPU or wall-clock time, and its hardware speed. Keep the 4.4 s cutoff until measured.
