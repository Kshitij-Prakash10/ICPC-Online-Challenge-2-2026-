# ICPC agent ordering problem review (repository documents: README.md, SCORER_README.md, files/local_scorer.cpp)

Scope and method. Primary sources are the three repository files at commit `51efa03` ("Add problem statement/review README, local scorer audit README, and reference scorer", 2026-12-08; the only prior commit is a one-line "Initial commit"). No original contest PDF/zip is in the repo, so the README's transcription of the statement is the only statement available; anything below that says "the statement says" means "README.md section 1 says". Claims were checked by compiling `files/local_scorer.cpp` (`g++ -O2 -std=c++17 -Wall -Wextra`, compiled with zero warnings) and running it on both worked examples, hand-made edge-case instances/outputs, a brute-force Python enumerator, and a synthetic N=500 instance (scratch files in `/tmp/claude-0/s/497404932109/scratchpad/`: `ex1.in`, `ex2.in`, `n1.in`, `n2.in`, `slack.in`, `big.in`, `big.out`, `brute.py`, `dbl.cpp`). Source labels: [README] = /home/user/ICPC-Online-Challenge-2-2026-/README.md, [SCORER_README] = /home/user/ICPC-Online-Challenge-2-2026-/SCORER_README.md, [scorer] = /home/user/ICPC-Online-Challenge-2-2026-/files/local_scorer.cpp, [experiment] = my runs in the scratchpad.

## Q1. What exactly is the score function, its scale/normalisation, and which terms dominate?

### Takeaway
Points = 100 · (Q+G)/U · exp(−Cost/B) · exp(−0.002·E), with U = Q + 100(N−1), computed per test with no jury normalisation, so each test is in [0,100). The three controllable factors each have a bounded lever (quality roughly 1/3..1 when Q_i average about 50; cost factor in [e^−1, 1]; risk factor in [e^−0.998, 1]). Per adjacency the S and R terms trade off as S/(Q+G) against 0.002·R, so on large N (Q+G of order 5·10^4 or more) one unit of R is worth about 100+ units of S: risk avoidance can outweigh collaboration gain on the biggest tests, while on small N, S dominates R by orders of magnitude.

### Cited Findings
- Statement problem: choose a permutation π of N agents (1 ≤ N ≤ 500); T_k = L0 + Σ_{h<k} O_{π_h}; Cost_k = p_in(π_k)·T_k + p_out(π_k)·O_{π_k}; constraints: precedence u→v gives pos(u) < pos(v); l_i ≤ pos(i) ≤ r_i; Cost ≤ B; every agent exactly once; any violation scores 0 — [README](README.md) lines 21–47.
- Input format: header `N L0 B` (1 ≤ L0 ≤ 200 000, 1 ≤ B ≤ 10^15); N lines `Q_i O_i p_in p_out` with Q real in [0,100], O integer in [0,50 000], prices integers in [1,10 000]; N×N S (reals in [0,100], S_ii = 0); N×N R (reals in [0,1], R_ii = 0), both directed; then M (0 ≤ M ≤ 5000) edges forming a DAG with distinct edges; then N interval lines. Real tokens have 1–3 integer digits and an optional `.` followed by 1–3 digits, with no sign or exponent. Tokens are whitespace-separated with arbitrary line breaks. A feasible order is guaranteed to exist — [README](README.md) lines 51–72.
- Output: exactly N decimal integers, leading zeros allowed up to 10 digits per token, no sign, nothing else on stdout — [README](README.md) lines 76–80.
- Score: Q = ΣQ_i (constant), G = Σ_{k<N} S_{π_k,π_{k+1}}, E = Σ_{k<N} R_{π_k,π_{k+1}}, U = Q + 100(N−1); Points = 100·(Q+G)/U·e^{−Cost/B}·e^{−0.002E}; if U = 0 (iff N=1 and Q_1=0) quality := 1; Cost = B gives factor e^{−1}; Cost > B is invalid — [README](README.md) lines 84–98.
- The statement notes E can reach 499 at N=500, giving e^{−0.998} ≈ e^{−1}, "comparable in magnitude" to the gain and cost factors — [README](README.md) line 99.
- Contest rules: 25 preliminary tests and 100 final tests (4 siblings per preliminary test with the same N and generator family). Tests are judged independently. "Only the last submission with a positive total score is used for system testing" — [README](README.md) lines 100–104.
- Verified numbers: e^{0.998} = 2.7129 and e^{−0.998} = 0.3686 — [experiment].
- Scale check: N=1 instance with Q_1=0 (U=0) and cost 43/100 gives quality 1, so Points = 100·e^{−0.43} = 65.0509. N=2 instance with all Q=0 and S=0 is **valid with 0 points** (Q+G = 0) — [experiment] (`n1.in`, `n2.in`).
- Synthetic N=500 instance (Q_i ~ U[0,100], S ~ U[0,100], R ~ U[0,1], planted permutation, B = 1.1 × planted cost) scored 16.31 for the planted (unoptimised) order — [experiment] (`big.in`).

### Inferences
- Points is always strictly < 100 because Cost ≥ L0·Σp_in ≥ 1 > 0. Points ≥ 0, and it is 0 for a valid order only when Q+G = 0.
- Log decomposition: ln Points = ln 100 − ln U + ln(Q+G) − Cost/B − 0.002E. Cost and E enter **exactly linearly** in log-space; only ln(Q+G) is nonlinear, and Q+G changes slowly. So SA deltas for cost and risk are exact, and the gain delta is ln((Q+G+ΔG)/(Q+G)).
- Per-edge exchange rate: changing one adjacency changes the log-score by ≈ ΔS/(Q+G) − 0.002·ΔR. S has a per-edge range of 100 and R a range of 1. So S dominates per edge iff 100/(Q+G) > 0.002, i.e. Q+G < 50 000. With Q_i averaging 50 and G about 50–100 per edge, Q+G ≈ 100N..150N, so the crossover is around N ≈ 330–500. On the largest tests the R matrix carries comparable or more per-edge weight than S. On small-N tests S dominates R by 10–100×. A natural ATSP edge weight is w_ij = S_ij − 0.002·(Q+G)·R_ij, with Q+G re-estimated periodically.
- Global levers, assuming random uniform matrices: a random order gives G ≈ 50(N−1) and E ≈ 0.5(N−1). An optimised Hamiltonian path can approach G ≈ 100(N−1) (quality from about 2/3 to about 1, ×1.5) and E ≈ 0 (risk factor from e^{−0.5} to 1, ×1.65). The cost lever is at most e^{(Cost_hi − Cost_lo)/B} ≤ e^{1 − Cost_min/B}, and only the variable part of the cost is controllable (see Q5). When B ≫ Cost (e.g. B = 10^15 versus maximum cost 6.4·10^13), the cost factor is ≥ e^{−0.064} and essentially irrelevant.
- The statement's "U is an upper bound on Q+G" holds because S_ij ≤ 100, so quality ≤ 1.

### Gaps
- The actual test generator families, the distributions of Q/S/R/O/prices, and how B is set relative to the minimum cost are not in the repo, so which regime dominates on real tests cannot be determined. See Q4 for the README's unsupported claim about "three controlled test families".
- Whether the contest total is the plain sum of the per-test Points (presumably) is not stated explicitly.

## Q2. Can total cost overflow 64-bit integers, and what precision issues exist?

### Takeaway
No overflow is possible. The true worst-case cost is 6.3625·10^13 (the README and SCORER_README both state about 1.26·10^14, about 2× too high), far below both INT64_MAX (9.22·10^18) and 2^53 (9.007·10^15). Because every cost quantity is an integer below 2^53, double arithmetic on cost is also exact. The README's claim that double "suffers precision drift" for integer cost is wrong, although int64 remains the cleaner choice. B (≤ 10^15) also fits exactly in a double. Real-valued Q/S/R have at most 3 decimals, so ×1000 fixed point is exact.

### Cited Findings
- README claims max cost ≈ 1.26×10^14 and says double "suffers precision drift during millions of incremental += / -= updates and can misjudge tight budgets" — [README](README.md) line 261. SCORER_README repeats ≈1.26×10^14 — [SCORER_README](SCORER_README.md) line 95.
- Exact worst case (N=500, L0=2·10^5, all O=5·10^4, all p_in=p_out=10^4): Cost = Σ_k 10^4·(2·10^5 + (k−1)·5·10^4) + 500·10^4·5·10^4 = **63 625 000 000 000 ≈ 6.36·10^13**, split into a fixed part of 1.25·10^12 (Σ p_in·L0 + p_out·O) and a variable part of 6.2375·10^13. That is 0.0071 × 2^53 — [experiment]. The README figure is about double this, consistent with using N² instead of N(N−1)/2 pairs (inference).
- Largest single product: p_in·T_k ≤ 10^4 × (2·10^5 + 499·5·10^4) = 2.515·10^11, which fits int64 trivially — [experiment] arithmetic.
- 50 million random signed integer increments (|x| < 5·10^8) applied to a double starting at 6·10^13 showed 0 mismatches against int64 — [experiment] (`dbl.cpp`: `int64=61604326275654 double=61604326275654 mismatches=0`).
- The scorer keeps `initial`, `budget`, `length`, `pin`, `pout`, `context`, `cost` as `long long` and Q/S/R/sums as `long double` — [scorer](files/local_scorer.cpp) lines 21, 23–25, 30–31, 66–67.
- Real tokens have ≤ 3 decimals, so the README recommends ×1000 fixed point — [README](README.md) lines 262–263, 62–65.

### Inferences
- In fixed point ×1000, G ≤ 100 000·499 ≈ 5·10^7 and E ≤ 1000·499. Both fit easily in int64, even in int32.
- The scorer parses decimals into `long double`, which is not exactly representable (e.g. 0.1). Differences between a solver's exact fixed-point G/E and the scorer's long-double sums are around 1e−17 relative, irrelevant to the 10-decimal printed points except at ties.
- The budget comparison is exact integer arithmetic in the scorer (`cost > budget`, line 77). The only budget-precision risk is a solver that computes cost in floating point *with non-integer intermediates*, for example after scaling by 1/B. Keep cost as an integer and compare it to B as an integer.
- Score precision: points use `long double` and `std::exp`. Portability: `long double` is 80-bit on x86-64 Linux, 128-bit on aarch64 Linux, and 64-bit on MSVC/Apple-ARM. Printed points could differ in the last digits across platforms, which does not matter for validity.

### Gaps
- None material. The official judge's arithmetic is unknown, but the local scorer's choices are safe.

## Q3. Does local_scorer.cpp match the statement exactly? Line-by-line audit, bugs and discrepancies

### Takeaway
The scoring formula, validity checks, and budget comparison match the statement exactly. It reproduces both worked examples to 10 decimals, and brute force confirms both example outputs are optimal. The defects are robustness and documentation issues, not scoring bugs: (a) an unreadable header exits 2 **silently**, contrary to SCORER_README; (b) instance reads after the header are unchecked (an uninitialised `m` is UB on a truncated file); (c) it is more lenient than the statement on output whitespace (accepts \t, \v, \f); (d) a dead `token.empty()` check; (e) SCORER_README miscounts the file as 89 lines (it is 88; the 3,764 bytes is correct) and overstates max cost 2×.

### Cited Findings
Line-by-line ([scorer](files/local_scorer.cpp)):
- L12–15: `argc != 3` → usage to stderr, exit 2. Confirmed — [experiment].
- L17–19: the open failures for instance/output print to stderr and exit 2.
- L22: `if (!(in >> n >> initial >> budget)) return 2;` exits **with no message**. A garbage instance gives exit=2 with empty stderr — [experiment] (`bad.in`). SCORER_README says the header case "prints error to stderr" — [SCORER_README](SCORER_README.md) line 60. **Discrepancy.**
- L22: `n` is not range-checked (n ≤ 0 is accepted; n = 0 gives U = −100). This only matters for malformed instances.
- L26–29, L32–33, L35–39: no stream-state checks on any instance read. `int m;` (L34) is uninitialised if `in >> m` fails, so `std::vector edges(m)` (L36) is undefined behaviour. Edge endpoints and l/r are not bounds-checked, so a bad instance means out-of-range vector indexing at L59/L64. SCORER_README correctly says there is "No Input Instance Validation" — [SCORER_README](SCORER_README.md) lines 110–112.
- L27/L32–33: Q/S/R are read with `>> long double`, which accepts formats the statement forbids (`1e-3`, `.5`, signs). That is harmless for valid instances, but it does not validate the statement's real-token grammar ([README](README.md) lines 62–65).
- L41–44: `invalid` prints `valid: no`, `reason`, `points: 0.0000000000` and returns 1, so the exit code is 1. Confirmed — [experiment].
- L46–61: reads exactly N whitespace-delimited tokens. EOF gives "not enough agent identifiers" (confirmed with `2 1 3`). Length must be 1–10 and all `isdigit`: `+2` is rejected, `0000000002` (10 chars) is accepted, `00000000002` (11 chars) is rejected (all confirmed). `token.empty()` (L49) is dead code because `>>` never yields an empty string. The value is accumulated in `long long` (max 9 999 999 999 for 10 digits, no overflow) and checked against [1,N] (L55; `0` is rejected). The duplicate check comes **before** the interval check (L58 then L59), and both happen per token in reading order, so the first violation encountered in position order determines the reported reason. Example: `2 1 4 3 9` reports "position interval violated", not "extra output token" — [experiment].
- Statement output rule: "separated by spaces or line breaks" ([README](README.md) line 77). The scorer accepts any `isspace` separator; tokens separated by `\t\v\f` scored as valid — [experiment]. This is a **lenient discrepancy**: an official judge might be stricter. The statement's input section does permit tabs, but its output section says only spaces/line breaks.
- L62–63: any further non-whitespace token gives "extra output token". Trailing whitespace or newlines are fine — [experiment].
- L64: the precedence check over all edges runs after the full permutation is read. `2 3 1 4` on Example 1 gives "precedence constraint violated" — [experiment]. N in-range distinct tokens imply a permutation, so no separate completeness check is needed (correct).
- L66–76: `cost += pin[a]*context + pout[a]*length[a]; context += length[a];` exactly matches T_k and Cost_k. G/E use adjacent pairs k=1..N−1. Correct.
- L77: `cost > budget` is invalid, so Cost = B is valid with factor e^{−1}. This matches the statement ([README](README.md) line 98). Example 2's tight 301 ≤ 302 is accepted — [experiment].
- L78–81: `upper = qsum + 100(n−1)`; `quality = upper == 0 ? 1 : (qsum+gain)/upper`; points = 100·quality·exp(−cost/budget)·exp(−0.002·risk). This **exactly matches** the stated formula. `upper == 0` uses exact float compare, which is safe because Q_i ≥ 0 parsed from text, so the sum is exactly 0 only if every Q_i is 0.
- L82–87: prints cost/budget, gain and risk to 6 decimals, points to 10 decimals. This matches the SCORER_README sample output — [SCORER_README](SCORER_README.md) lines 35–41.
- Example 1, output `2 1 3 4`: cost 113/150, gain 35, risk 0.09, points 14.0714859355 (matches the README). Only 2 of 24 permutations are feasible (`2 1 3 4` at 14.0715 and `1 2 3 4` at 11.6479), so the sample is optimal — [experiment] (brute force).
- Example 2, output `2 3 1` (and `3 2 1`): cost 301/302, points 0.1836316438 (matches). Orders with agent 1 earlier cost 10 301 or 20 301 and are invalid — [experiment].
- Performance: on an N=500 instance the scorer runs in 0.07–0.14 s wall, consistent with SCORER_README's "~80–120 ms" — [experiment]; [SCORER_README](SCORER_README.md) line 116.
- File size: `wc -c` = 3764 bytes and `cat -n` = 88 lines. SCORER_README says "89 lines, 3,764 bytes" — [SCORER_README](SCORER_README.md) line 14. A minor miscount, perhaps counting a trailing line.
- SCORER_README's line references (46–48, 49–52, 53–55, 58, 59, 62–63, 64, 66–77, 79) are accurate — [SCORER_README](SCORER_README.md) lines 69–86, compared against [scorer](files/local_scorer.cpp).

### Inferences
- For any **valid instance**, the scorer computes exactly the statement's score and validity. No scoring bug was found.
- The SCORER_README's planted-permutation generator advice ([SCORER_README](SCORER_README.md) line 112) is sound: it guarantees acyclicity, interval consistency and budget feasibility. I used it for `big.in`.
- Solvers should print with single spaces and a trailing newline to be safe against a stricter official judge.

### Gaps
- Whether the official judge is identical to this local scorer (whitespace strictness, reason ordering, precision) cannot be verified from the repo. README line 269 asserts "The official scorer immediately marks your output invalid (`extra output token`)", but the repo only shows the local scorer's behaviour.

## Q4. What does the README recommend, and are the recommendations sound?

### Takeaway
The overall architecture is reasonable: transitive closure, interval tightening, EDF to get a structurally feasible order, a cost-repair phase, and then SA on the log-objective with swap, relocate, 2-swap and Or-opt moves, using int64/fixed-point and fast I/O. The O(1) swap and relocate deltas are correct. Several claims are wrong or unsupported, though: the "three NP-hard problems" table mislabels the polynomial feasibility part; the Step 2 "slack-aware safe" rule is **incorrect** (concrete 2-agent counterexample below); "three controlled test families described in the problem statement" have no basis in the transcribed statement; the double-drift and 1.26e14 figures are wrong (Q2); and the O(1)/O(N/64) costs of some moves ignore the maintenance of prefix structures.

### Cited Findings
- §3.1 table: calls the problem a hybrid of "three classic NP-hard optimization problems", including "Hard Structural Feasibility … 1|prec, r_j, d_j, p_j=1|−" — [README](README.md) lines 183–190. The README's own Step 1 then says this feasibility problem is solved exactly in polynomial time — [README](README.md) line 234. **Internal contradiction.**
- §3.2: Cost = Σ(p_in·L0 + p_out·O) + Σ_{h<k} O_{π_h}·p_in(π_k). Adjacent-swap ΔCost = O_y·p_in_x − O_x·p_in_y. Smith order: ascending O_i/p_in_i — [README](README.md) lines 194–207. **Verified correct algebraically**: swapping x (before) and y removes O_x·p_in_y and adds O_y·p_in_x. Smith follows because Cost_var = Σ_j w_j (C_j − p_j) with w = p_in and p = O.
- §3.3: the log objective and three regime "families": "Notice how L adapts across the **three controlled test families described in the problem statement**" — [README](README.md) lines 211–223. The statement as transcribed (lines 13–104) mentions only that final tests share a "generator family" with preliminary tests (line 102). It describes no cost/collaboration/risk families. **Unsupported**: either the transcription omitted text or the families were invented. The log transform also requires Q+G > 0, not just U > 0 (line 212). A valid order with Q+G = 0 has Points = 0 and ln is undefined — [experiment] (`n2.in`).
- Step 1: bitset transitive closure O(N³/64), plus "Garey & Johnson's (1976)" counting-based tightening of l/r, then EDF (ready agents with all predecessors placed and l_i ≤ k, minimum r_i) "100% guaranteed" to produce a valid order — [README](README.md) lines 229–234.
- Step 2 slack rule: s(d) = (d−k+1) − |{unscheduled j: r_j ≤ d}|. "Any ready agent i can be safely scheduled at k if r_i lies at or before the first deadline d* where s(d*) = 1 (if no s(d)=1, every ready agent is safe!)" — [README](README.md) line 238. **Counterexample**: N=2, agent 1 has interval [1,1], agent 2 has [1,2], with no edges. At k=1, s(1) = 1−1 = 0 and s(2) = 2−2 = 0, so no d has s(d)=1 and the rule declares both agents safe. Both have O/p_in = 1, a tie. Choosing agent 2 first gives order `2 1`, which the scorer rejects with "position interval violated" — [experiment] (`slack.in`). The correct condition: scheduling i at k decreases s(d) by 1 for every d < r_i, so i is safe iff r_i ≤ (the first d with s(d) = 0) when s ≥ 0 everywhere. The README's "s(d*) = 1" threshold is off by one and misses s jumping from ≥2 to 0, because s(d+1) − s(d) = 1 − |{j: r_j = d+1}| can drop by more than 1. Deadline counting alone also ignores release times and precedences among the remaining jobs.
- Step 2 fallback: SA minimising Cost subject to structure until Cost ≤ B — [README](README.md) line 239. Sound as a heuristic. A feasible order is guaranteed to exist (line 72), but finding it is not guaranteed by this method.
- Step 3 moves — [README](README.md) lines 242–254:
  - Adjacent-swap validity check `!succ[x][y] && k+1 ≤ r_x && k ≥ l_y` is correct and complete. Only the interval of the two moved agents changes, and only the x→y precedence can be violated.
  - The relocate stop rule (stop when `succ[x][y]` or `l_y == t`) plus `t ≤ r_x` is correct for right slides, and the accumulated ΔCost += O_y·p_in_x − O_x·p_in_y is correct. Equivalently, ΔCost = p_in_x·ΣO(passed) − O_x·Σp_in(passed).
  - 2-swap: the "bitset mask of intermediate agents in O(N/64)" and "prefix sums give ΔCost in O(1)" claims hide maintenance costs. Building the mask of π_{a+1..b−1} is O(b−a) unless positional prefix bitsets are maintained, and those, like the prefix sums of O and p_in by position, must be rebuilt (O(N) or O(N²/64)) after each accepted move. The correct 2-swap delta is ΔCost = (O_y − O_x)·P_M + (p_in_x − p_in_y)·O_M + O_y·p_in_x − O_x·p_in_y, where M is the middle block and P_M, O_M are its sums of p_in and O (my derivation; the README does not give it).
  - The Or-opt block-shift rationale (preserve internal high-S/low-R links) is sound.
- §5 pitfalls — [README](README.md) lines 258–269: (1) "always int64, never double" is a fine recommendation, but its justification is wrong (Q2). (2) ×1000 fixed point is sound. (3) The fread timing "< 15 ms" and the cin figure "200–350 ms" are unverified. The scorer's ifstream parse of a full N=500 instance took 70–140 ms in my test. (4) The N=1 guard is sound, but it should be generalised to Q+G = 0. (5) The no-extra-stdout rule is consistent with the scorer.

### Inferences
- The EDF exactness claim is plausible as a classical result: single-machine unit-time scheduling with integer release dates, deadlines and precedences is polynomially solvable by making release dates and deadlines consistent with precedences, then running EDF. Because N jobs fill exactly N slots, a schedule with no lateness has no idle time, so it is a valid permutation. EDF must break ties consistently (e.g. by topological order), and "ready" must mean all predecessors already placed. The README's counting-based tightening is stronger than needed, which is harmless. I could not confirm the "Garey & Johnson (1976)" citation from the repo. My recollection is that their counting/backscheduling papers are about two-processor scheduling (J. ACM 1976; SIAM J. Comput. 1977). Treat the attribution as uncertain.
- The "Exact Polynomial Feasibility" in Step 1 covers precedence and intervals only, not budget. With the budget, feasibility contains 1|prec|Σw_jC_j as a decision problem, which is NP-hard in general (Lawler 1978, from memory, not verified here). So the "budget-feasible order exists" guarantee does not make it easy to find.
- The recommendation to optimise ln Points directly with SA is sound and exact for the cost and risk terms (Q1). An alternative worth noting: precompute the combined edge weight w_ij = S_ij − 0.002(Q+G)R_ij, because R can dominate at large N.

### Gaps
- No solver code, benchmark results, or test instances are in the repo (`reports/` and `research_notes/` are empty apart from this file), so none of the README's performance claims ("microseconds", "< 500 operations", "< 15 ms") can be confirmed empirically from repo material.
- The original statement text, to check whether "three test families" exists there, is not in the repo.

## Q5. Hidden structure: what does the cost decomposition imply?

### Takeaway
Cost = Cost_fixed + Σ_{i before j} O_i·p_in_j. This is a Linear Ordering Problem with a **rank-1** pair matrix C_ij = O_i·p_in_j, i.e. exactly single-machine Σw_jC_j with processing time O and weight p_in. Without precedences it is minimised by Smith's rule (sort ascending by O/p_in). Pairs need not be adjacent, so the cost depends on global order, while S and R depend only on adjacency. The two pull in different directions: cost wants a near-Smith global order, and S/R want a good Hamiltonian path. Every move's cost delta has a closed form via block sums of O and p_in.

### Cited Findings
- The decomposition and the adjacent-swap delta — [README](README.md) lines 197–203 (verified algebraically; see Q4).
- The fixed part Σ(p_in·L0 + p_out·O) is order-invariant. In the worst-case instance it is 1.25·10^12 of 6.36·10^13, while the variable part is 6.24·10^13 — [experiment]. L0 only shifts the constant, and p_out never affects ordering.
- Example 2 illustrates that the budget acts as an implicit ordering constraint: the large-O, cheap-reader agent must go last — [README](README.md) lines 174–177. Smith ratios are 100/1 for agent 1 and 0/100 for agents 2 and 3, so Smith order puts agent 1 last, matching the only valid orders — [experiment].

### Inferences
- The cost depends on order only through which side of each pair i, j each agent lies, so any block move has delta = Σ over swapped pairs (O_b·p_in_a − O_a·p_in_b). For relocating x past block M: ΔCost = p_in_x·O(M) − O_x·p_in(M) (moving right), or the negation (moving left).
- With the precedence DAG and intervals, Smith's rule is no longer optimal. 1|prec|Σw_jC_j is NP-hard in general, but Sidney decomposition gives 2-approximations and is exact for series-parallel orders (literature, unverified here). The README does not mention Sidney decomposition, which is a natural Phase-1 cost-minimising construction.
- Agents with O_i = 0 add nothing to successors' costs, so cost never penalises placing them early. Agents with small p_in barely care how late they run.
- Cost/B enters ln Points linearly, so a pair-swap's exact log-score effect is −(O_b·p_in_a − O_a·p_in_b)/B. That is directly comparable with ΔS/(Q+G) and −0.002·ΔR in a single scalar edge/pair objective.

### Gaps
- Without the real generator, how far the minimum-cost order is from B (i.e. how binding the budget is) and how strongly Smith order conflicts with good S/R paths on real tests cannot be quantified.
