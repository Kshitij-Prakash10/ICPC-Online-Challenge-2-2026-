# Heuristics and Contest Practice for "openJiuwen AI Workflow Optimization" (ICPC Online Challenge 2, 2026, Problem A)

Scope note: the problem statement used here is the local copy in `/home/user/ICPC-Online-Challenge-2-2026-/README.md` (sections 1, 4, 5), cited below as [README](README.md). Web *fetching* failed in this session for codeforces.com and huawei.com (host not allowed in the sandbox network), so every web fact below comes from search-result snippets/abstracts rather than full page reads; treat date/format details as "verified at snippet level". Formulas marked "derived" are my own algebra from the statement, not quoted from a source. Recommendations are explicitly labelled as such.

## 1. Contest context: what is the ICPC Online Challenge (Huawei) and what is openJiuwen?

### Takeaway
The "2026 ICPC Online Challenge 2 powered by Huawei" is a Codeforces-hosted, individual, Huawei-sponsored optimization challenge (contest 2281) with a large cash prize and a World Finals guest invitation; openJiuwen is indeed Huawei's open-source (Apache-2.0) AI-agent platform, so the problem's "background" is Huawei-branded flavour text. Exact dates and time limits are inconsistent across sources and must be checked on the live Codeforces page.

### Cited Findings
- Contest listing: "ICPC 2026 Online Challenge 2 powered by Huawei" is Codeforces contest 2281 — [Codeforces contests/2281](https://codeforces.com/contests/2281); announcement blog — [Codeforces blog 159049](https://codeforces.com/blog/entry/159049); ICPC registration page — [icpc.global finder](https://icpc.global/regionals/finder/Online-Challenge-2027).
- Dates conflict across sources: one search summary of the Codeforces homepage gives start 8 Dec 2026 11:00 UTC and finish 22 Dec 2026 10:59 UTC; another summary of a Codeforces blog says 8 Dec 11:00 UTC to 9 Dec 01:00 UTC (14 h); the ICPC finder page shows "Challenge Starts 11-05 11:00, Challenge Ends 11-19 10:59" — [Codeforces blog 159049](https://codeforces.com/blog/entry/159049); [Codeforces blog list](https://codeforces.com/blog/Brazil999); [icpc.global finder](https://icpc.global/regionals/finder/Online-Challenge-2027). **Unresolved conflict** — check the live page.
- The ICPC finder page names the featured problem "Optimal Multi-Agent Collaboration Routing" (possibly the official/marketing title for this same task; not confirmed identical to "openJiuwen AI Workflow Optimization") — [icpc.global finder](https://icpc.global/regionals/finder/Online-Challenge-2027).
- Prize eligibility requires both a Codeforces account and ICPC Global registration for the event (organizer comment) — [Codeforces blog 159049](https://codeforces.com/blog/entry/159049).
- Prior edition format (ICPC 2025 Online Winter Challenge powered by Huawei, 26 Dec 2025 – 11 Jan 2026): single problem prepared by Huawei, individual competition, generative AI / AI-assisted coding tools permitted (participant remains responsible), top prize €12,000 plus travel and a guest invitation to the 50th ICPC World Finals — [Codeforces blog 148541](https://codeforces.com/blog/entry/148541). A search snippet also reports the same €12,000 + WF-guest grand prize and "AI tools allowed" for the 2026 Challenge 2 — [Codeforces blog 159049](https://codeforces.com/blog/entry/159049).
- Another 2026 Huawei challenge ("Scheduling Algorithm for Collaborative Inference System") ran 14–28 Aug 2026 on Codeforces — [Codeforces blog 155962](https://codeforces.com/blog/entry/155962).
- Huawei says it has co-hosted ICPC challenges since 2019 with >100,000 participants; the Nov 2025 Third ICPC Challenge Championship (Shanghai) problem was "Memory Management for Large Language models"; the 2025 WF challenge (Baku) was about optimizing photos in a mobile gallery, won by Univ. of Tokyo, whose win reportedly relied on a "last-minute breakthrough in dynamic programming" — [Huawei news 2025/11](https://www.huawei.com/en/news/2025/11/icpc-challenge-championship-ai); [PR Newswire, WF 2025](https://www.prnewswire.com/il/news-releases/huawei-shares-industrial-challenges-at-the-2025-icpc-world-finals-302552409.html); [Huawei Tech Cares feature](https://www.huawei.com/en/media-center/tech-cares/2025/transform-talks-tokyo-winners).
- Scoring/testing rules for this problem (from the statement itself): absolute score per test in [0,100] with no jury normalization; 25 preliminary tests; 100 final tests (each preliminary test has 4 siblings with same N and generator family, fresh seeds); each test judged independently; only the **last submission with positive total score** is used for system testing — [README](README.md).
- openJiuwen: Huawei's open-source agent platform ("Precise, Simple, Efficient, Engineering Production-Ready AI Agents Platform", ICLR 2026 expo talk) — [ICLR 2026 expo](https://iclr.cc/virtual/2026/expo-talk-panel/10020574). Components: openJiuwen Core (SDKs), Studio (low-code builder), Ops (AgentOps) — [gitcode docs](https://gitcode.com/openJiuwen/agent-studio/blob/v0.1.7/docs/en/1.%20Product%20Overview.md). Python package on PyPI — [pypi openjiuwen](https://pypi.org/project/openjiuwen/0.1.9/). Open-source edition of Huawei Cloud AgentArts, sharing >90% kernel with the enterprise edition — [Huawei Cloud AgentArts](https://www.huaweicloud.com/product/agentarts/openJiuwen.html); [Huawei news 2026/6](https://www.huawei.com/en/news/2026/6/inspire-agenticera-agenticinfra). Multi-agent "Agent Swarm" component reported — [It's FOSS](https://itsfoss.com/news/openjiuwens-agent-swarm/). Reported adoption figures differ by date (30k stars/1.2M downloads in June 2026 vs 50k stars/3.29M downloads in Sept 2026) — [Huawei Connect 2026 via Malay Mail](https://www.malaymail.com/news/money/mediaoutreach/2026/09/18/huawei-cloud-rolls-out-enterprise-ai-products-across-the-board-building-an-open-agentic-cloud/488553).

### Inferences
- Because scores are absolute per test (not relative to best), every test contributes up to 100 and an invalid output on one test costs that full test only; robustness (never invalid) dominates marginal gains.
- The "last positive submission counts" rule means a buggy last submission that still scores >0 on preliminaries will replace a better earlier one — always resubmit your best known version at the end.
- "AI tools allowed" (verified for the 2025 Winter edition, snippet-level for 2026) means using LLM assistance for boilerplate (parser, scorer, generator) is legitimate.

### Gaps
- Time limit, memory limit, allowed languages, and submission-rate limits for problem A were not found (Codeforces pages could not be fetched). Check the problem header on Codeforces.
- Which date range is authoritative (Nov vs Dec; 14 h vs 14 days) is unresolved.
- No public editorial / winners' write-up for this problem or for the 2025 Huawei online challenges was found.

## 2. Constructing an initial feasible solution reliably

### Takeaway
Feasibility (precedence + windows) is a classical single-machine unit-time scheduling problem with release dates/deadlines/precedence; Garey–Johnson-style deadline modification followed by EDF list scheduling is the standard reliable constructor, after which a cost-aware greedy and a cost-only local search handle the budget.

### Cited Findings
- Garey & Johnson (J. ACM 1976, two processors, unit times, deadlines, precedence): construct "modified deadlines" to remove inconsistencies, then list-schedule by non-decreasing modified deadline; a schedule meets the modified deadlines iff it meets the originals; 1977 SIAM paper adds start (release) times — [scispace PDF](https://scispace.com/pdf/two-processor-scheduling-with-start-times-and-deadlines-55mwu7ccwe.pdf); [Bohrium summary](https://www.bohrium.com/paper-details/scheduling-tasks-with-nonuniform-deadlines-on-two-processors/814535797997830145-2464); [UU tech report 1996-12](https://ics-archive.science.uu.nl/research/techreps/repo/CS-1996/1996-12.pdf).
- The repo's roadmap proposes: bitset transitive closure; forward pass raising l_u (ancestors), backward pass lowering r_u (descendants); then EDF (ready = all preds placed and l_i ≤ k, pick min r_i); then a slack-aware variant that picks min Smith ratio O_i/p_in_i among deadline-safe ready agents; fallback cost-SA if Cost > B — [README §4](README.md).
- Smith's rule: unconstrained cost is minimized by ascending O_i/p_in_i; adjacent swap changes cost by O_y p_x − O_x p_y — [README §3.2](README.md).

### Inferences (recommendations)
- For the one-machine case, simple propagation is: `l_v = max(l_v, l_u+1)` along edges in topological order and `r_u = min(r_u, r_v−1)` in reverse; plus counting (descendants with r ≤ d force r_u ≤ d − count). Then verify EDF output; if EDF ever fails on a test, fall back to a repair/backtracking search (should not happen if the existence guarantee + correct propagation holds, but code defensively).
- Do not rely on EDF alone: build several constructions (EDF; slack-safe Smith greedy; slack-safe greedy maximizing S−λR with Smith tie-breaks; random tie-breaks) and keep the best feasible one by true score.
- Safety check for greedy choice at position k (my recommendation, standard Hall-type test): after choosing agent i, for every deadline d ≥ k+1, #unscheduled agents with r ≤ d must be ≤ d − k. Also ensure that releases do not create idle gaps: some unscheduled agent must be ready at each step (check with lookahead or just let EDF repair).
- Budget feasibility: Cost is "fixed part + Σ_{h<k} O_{π_h} p_in_{π_k}" (README §3.2). Minimizing it under precedence/windows is 1|prec,r_j,d_j,p_j=1|ΣwC-like (NP-hard in general), so run a dedicated phase: SA/hill-climb on Cost alone (insertion + swap moves) until Cost ≤ B; Example 2 shows the budget can be the binding constraint.

### Gaps
- No source found on whether the official generator produces windows that make EDF trivial or tight; build a local generator with tight windows to test.

## 3. Local-search neighbourhoods, O(1)/O(L) deltas, fast feasibility checks

### Takeaway
All useful moves (adjacent swap, insertion/shift, arbitrary swap, block move/Or-opt, block reversal) have O(1) cost deltas given prefix sums of O and p_in over the current order, plus O(1) edge deltas for S/R (O(L) for reversal); precedence feasibility can be checked with "max predecessor position / min successor position" over direct edges, and windows only matter for elements whose position changes.

### Cited Findings
- Adjacent swap, relocate (slide step-by-step accumulating O_y p_x − O_x p_y), non-adjacent swap with prefix sums, and Or-opt block shift of 2–4 agents are proposed in the repo roadmap; Or-opt is "essential for high-S/low-R instances" to keep chains intact — [README §4](README.md).
- In asymmetric 2-opt, reconnection requires inverting one fragment, and the delta must include δ = (forward path weight − reversed path weight) of that fragment — [Hoos & Stützle SLS ch.8](https://www.cs.ubc.ca/~hoos/SLS-Internal/ch8.pdf) / [Glover TSP heuristics](https://leeds-faculty.colorado.edu/glover/Publications/TSP.pdf) (snippet-level); Or-opt is a member of the k-exchange family with 2-opt/3-opt — [DM841 slides](https://imada.sdu.dk/u/marco/DM841/slides/dm841-hr-tsp-ls.pdf).
- SOP local search: the SOP is ATSP with precedence constraints (a path from start to end vertex respecting visiting orders) — [Libralesso et al., arXiv 1911.12427](https://ar5iv.arxiv.org/html/1911.12427).

### Inferences (derived formulas — my algebra from the README cost decomposition)
Let `PO[k]`, `PP[k]` be prefix sums of O and p_in over the current permutation, `O(X)`, `P(X)` sums over a set/segment X.
- **Block move right**: block A (positions a..b) moved after segment M (b+1..c): ΔCost = O(M)·P(A) − O(A)·P(M). Single-element insertion is A = {x}. Symmetric for left moves (swap roles). O(1).
- **Swap x (pos a) with y (pos b), middle M = a+1..b−1**: ΔCost = [p_x O(M) − O_x P(M)] + [O_y P(M) − p_y O(M)] + [O_y p_x − O_x p_y]. O(1).
- **Reverse block A = (a_1..a_L)**: ΔCost = Σ_{i<j} (O_{a_j} p_{a_i} − O_{a_i} p_{a_j}) — O(L) with running sums; S/R internal delta Σ_k (S[a_{k+1}][a_k] − S[a_k][a_{k+1}]) etc. O(L). Precedence: reversal is infeasible if any precedence edge lies inside the block (check with closure bitset: OR of succ masks of block ∩ block mask), so reversal will often be illegal in dense DAGs — low priority move.
- **Adjacency terms**: each move breaks ≤3 edges (insertion/block move) or ≤4 (swap) and creates as many; Δ computed from fixed-point int64 S and R (README §5 recommends ×1000 fixed point).
- **Score delta**: use the exact log objective L = ln(Q+G) − Cost/B − 0.002E (README §3.3) — compute ln(Q+G+ΔG) − ln(Q+G) exactly (one log per move, cheap) rather than the linearisation.
- **Precedence feasibility (direct edges suffice)**: if all direct edges u→v satisfy pos(u)<pos(v), the closure is satisfied. Moving element x right past segment M is legal iff no element of M is a successor of x (with closure bitsets: `succ[x] & mask(M)` = 0, or with direct edges: min position of x's direct successors > c). Moving a block A right past M additionally needs no edge from any element of A into M (OR of succ masks of A against M). Swap(a,b) needs: no edge x→M∪{y} and no edge M→y.
- **Window feasibility**: only moved elements change position. Insertion of x from a to c shifts M left by 1: need r_x ≥ c and l_y ≤ pos(y)−1 for all y in M; maintain per-position "slack-left = pos−l" and use a sliding scan (insertion is evaluated incrementally anyway, scanning t = a+1.. and stopping at the first blocker, as README §4 suggests — this gives all insertion targets of x in one O(N) sweep).
- After an accepted move, rebuild prefix sums/pos arrays over the affected range only (O(range)); acceptance rate in late SA is low, so this is cheap.

### Gaps
- Gambardella–Dorigo "SOP-3-exchange" (lexicographic path-preserving 3-exchange with labelling for O(1) precedence checks) was not retrieved; it is the classical SOP local search and worth reading if time permits.

## 4. Metaheuristics: SA, late acceptance, tabu, ILS, beam search; handling the budget

### Takeaway
In heuristic-contest practice, simulated annealing with a time-based temperature schedule is the default winner's tool; late-acceptance hill climbing is a parameter-light alternative; beam search suits constructive formulations. For the budget, a hard constraint is simplest and safe because the objective already penalises cost; a soft penalty is optional for very tight-budget families.

### Cited Findings
- Psyho (top heuristic competitor): only two techniques "worth knowing" in heuristic contests — Beam Search and Simulated Annealing; local-search alternatives to SA are "(almost always) bad"; start with hill climbing and convert to SA with two lines; a good schedule makes the acceptance rate slowly decrease; kicks/very high temperatures/complex transitions help escape optima; restarts and multiple runs are "rarely useful"; the limiting factor is iteration speed — [Psyho thread via threadreaderapp](https://threadreaderapp.com/thread/1605570944537280512.html); [Stelmaszczyk summary](https://adamstelmaszczyk.github.io/2023/09/06/psyhos-tips-for-programming-contests.html).
- "Almost every Topcoder Marathon or AtCoder Heuristic Contest winner probably used SA"; start temperature should be high enough to reach all states but no higher — [Borys Minaiev, Converging on SA](https://bminaiev.github.io/simulated-annealing).
- Compute temperature from the elapsed fraction of the time limit; if unsure start very high and end very low — [Codeforces blog 141033](https://codeforces.com/blog/entry/141033). terry_u16 has a 2026 lecture deck on heuristic algorithms (hill climbing with time-limit loop) — [Speaker Deck](https://speakerdeck.com/terryu16/tuna-camp-2026-jing-du-stage-hiyurisuteitukuarugorizumuru-men).
- Late Acceptance Hill Climbing (Burke & Bykov, EJOR 258(1):70–78, 2017; first at PATAT 2008): accept a candidate if it is no worse than the solution L iterations ago; applied to TSP, QAP, scheduling, timetabling; Step Counting Hill Climbing (Bykov & Petrovic 2016) compared favourably — [RePEc](https://ideas.repec.org/a/eee/ejores/v258y2017i1p70-78.html); [Wikipedia LAHC](https://en.wikipedia.org/wiki/Late_acceptance_hill_climbing); [Stirling TR192](https://www.cs.stir.ac.uk/~kjt/techreps/pdf/TR192.pdf).
- Repo roadmap: Phase 1 cost-SA to reach Cost ≤ B; Phase 2 SA on L(π) rejecting moves that violate precedence, windows or budget — [README §4](README.md).

### Inferences (recommendations)
- **SA skeleton**: T(t) = T0·(T1/T0)^(t/limit) (geometric in time); read the clock every 256–1024 iterations. Accept if Δ ≥ 0 or rand < exp(Δ/T).
- **Temperature scale** (derived order-of-magnitude, calibrate empirically): with N=500, Q+G is up to ~5·10^4, so one S-edge change of ±50 moves L by ~10^-3; one R-edge change of ±0.5 moves L by 10^-3; a cost change moves L by ΔCost/B. Start T0 ≈ 10^-3–10^-2·(typical |Δ|) and end ≈ 10^-5; better: sample 1000 random feasible move deltas at start and set T0 to the ~median |Δ|, T1 to ~1% of it. Psyho's acceptance-rate diagnostic is the tuning signal.
- **Move mix** (start): 40% single insertion (choose x, random target within [max pred pos+1, min succ pos−1] ∩ [l_x, r_x]), 25% block move (L=2–8), 20% swap, 10% adjacent swap, 5% reversal of short blocks. Tune per family by logging accept/improve rates per move type.
- **Budget**: keep it hard in Phase 2 (reject if Cost' > B) — cost is int64 exact so the check is free. If a family has B barely above minimum cost (Example 2 style), the feasible space can be disconnected under small moves; then allow infeasible states with penalty λ·(Cost−B)/B, adapt λ upward while infeasible, and only record a candidate as "best" if Cost ≤ B and fully validated (strategic oscillation).
- **Per-family behaviour**: the README identifies cost-dominated, collaboration-dominated (Max-ATSP-like) and risk-dominated (Min-ATSP-like) families; since all three are captured by one objective, a single SA works, but tune move mix per N/family using local generated instances.
- **ILS / kicks**: when no improvement for a long period, apply a double-bridge-like segment exchange (feasibility-checked) to the best solution and continue SA at moderate temperature (Psyho: kicks help; restarts rarely).
- **Beam search**: viable as a constructor (positions 1..N, state = placed set + last agent + cost so far; score = partial L + optimistic bound; enforce slack feasibility); beam width limited by N=500 × N candidates per step. Likely weaker than SA for final polishing, but a good diverse seed.
- **Tabu search**: possible (forbid re-inserting a moved agent for k iterations) but no evidence it beats SA here; low priority.

### Gaps
- No contest-specific evidence (write-ups) on which metaheuristic won this problem.

## 5. Exact / near-exact tools for small N, and LKH-style SOP ideas

### Takeaway
For small N, a Held-Karp-style DP over (subset, last agent) is natural because the context length T depends only on the set already executed; but the score is non-additive (ln(Q+G) and exp terms), so exact DP needs Pareto fronts or a Lagrangian/Dinkelbach iteration. LKH is state-of-the-art for SOP and inspires strong k-opt neighbourhoods, though full LKH-3 integration is heavy for a contest.

### Cited Findings
- LKH is highly effective on both TSP and SOP; LKH extended to SOP produced best-known solutions on large SOPLIB instances; a parallel B&B + LKH hybrid runs faster on large, heavily constrained instances — [Shobaki et al. (NSF PAR)](https://par.nsf.gov/servlets/purl/10463085); [Libralesso et al., arXiv 1911.12427](https://ar5iv.arxiv.org/html/1911.12427).
- LKH-3 extends LKH to ~40 TSP/VRP variants — [aitopics LKH-3](https://aitopics.org/tag/lkh-3). (Whether SOP is natively listed was not confirmed from retrieved text.)
- Libralesso et al. study tree-search (e.g., beam-search-style anytime) algorithms for SOP — [arXiv 1911.12427](https://ar5iv.arxiv.org/html/1911.12427).

### Inferences (recommendations / derived)
- **DP (derived)**: appending agent j to executed set S costs p_in_j·(L0+O(S)) + p_out_j·O_j — depends only on S — and adjacency depends on (last, j). So dp[S][last] can carry exact Cost and E/G; with the non-linear score, keep for each (S,last) a small Pareto set over (G, Cost, E), or maximise the linear surrogate G/(Q+G*) − Cost/B − 0.002E and iterate G* (Dinkelbach-like; ln is concave so the linearisation is an upper bound). Precedence/windows prune states (|S| = position count, so window check is exact). Practical up to N≈18–20 (2^20·20 states).
- For N ≤ 10, brute force over feasible permutations (DFS with pruning) is trivially exact and doubles as a test oracle for the SA.
- Since preliminary tests share N with final siblings (README), inspecting preliminary N values tells you whether small-N exact code is worth writing.
- Full LKH-3 is unlikely to be embeddable in a single-file contest submission; borrow the idea of segment-reversal-free 3-opt ("or-3opt", which preserves orientation and is therefore valid for asymmetric S/R) instead.

### Gaps
- No source confirmed the size distribution of N in the official tests beyond N ≤ 500 and the existence of N=500 tests.

## 6. Engineering practice: parsing, time, RNG, testing, never-invalid output

### Takeaway
Use an fread-based token parser with fixed-point integers, int64 cost, time-based loops with a safety margin, a fast xorshift-type RNG, a local generator + exact scorer, and a final validator that falls back to the last validated solution.

### Cited Findings
- Cost should be int64 (max ≈1.26·10^14); Q/S/R stored as fixed-point ×1000 int64 to avoid drift; fread token scanner parses 500k tokens in <15 ms vs 200–350 ms for naive cin; guard U=0 (N=1); print nothing but the N integers (extra tokens → invalid) — [README §5](README.md).
- Parsers must not rely on line breaks; output tokens may have leading zeros up to 10 digits, no sign — [README §1](README.md).
- Running SA repeatedly and keeping the best guards against unlucky runs (AHC-oriented implementation) — [981377660LMT SA code](https://www.github.com/981377660LMT/algorithm-study/blob/master/19_%E6%95%B0%E5%AD%A6/%E6%A8%A1%E6%8B%9F%E9%80%80%E7%81%AB%E4%B8%8E%E7%88%AC%E5%B1%B1%E6%B3%95/SimulatedAnnealing/SimulatedAnnealing.go); Psyho counters that restarts are rarely useful — [threadreaderapp](https://threadreaderapp.com/thread/1605570944537280512.html).
- Repo includes a local scorer guide — [SCORER_README.md](SCORER_README.md).

### Inferences (recommendations)
- **Time**: use `std::chrono::steady_clock`; stop optimisation at ~85–90% of the (to-be-confirmed) time limit; reserve time for final validation and output. Check whether the judge measures CPU or wall time.
- **RNG**: xorshift64/splitmix64 or `std::mt19937_64` with fixed seed for reproducibility in local tests; avoid `rand()`; avoid `%` bias issues only where it matters.
- **Never invalid**: maintain `best_valid` = a permutation that passed a full O(N + M) independent validator (permutation, edges, windows, int64 Cost ≤ B). Update only after full validation (cheap relative to SA if done only on new-best events, or throttle). Before printing, validate again; if it fails, print the EDF/Phase-1 solution, which was also validated. If even that fails (bug), print the best of whatever validates.
- **Local pipeline**: generator for the three families (cost-tight, S-rich, R-rich) at N ∈ {small, 50, 200, 500} with M up to 5000 and tight windows; build windows/budget from a planted feasible permutation to honour the existence guarantee; run the scorer over ≥50 seeds per family and compare average Points (and log-score) between versions; track per-test regressions, since final tests are siblings of preliminary ones.
- **Final submission hygiene**: given "last positive submission counts", the final submit should be the version with the best local average and zero invalid outputs across all local seeds.

### Gaps
- Judge time limit, CPU vs wall-clock measurement, compiler flags (e.g., -O2, pragma/AVX availability) on Codeforces for this problem were not verified.

## 7. Public write-ups / editorials for this or similar problems

### Takeaway
No editorial or winner write-up was found for this problem or for the 2025 Huawei online challenges; the most relevant public material is generic AHC/Topcoder SA guidance and SOP literature.

### Cited Findings
- Searches turned up announcements and results for Huawei ICPC challenges (2025 Winter Online Challenge, WF 2025 challenge, Third Challenge Championship) but no technical write-ups beyond a mention that the Univ. of Tokyo WF team used dynamic programming — [Codeforces blog 148541](https://codeforces.com/blog/entry/148541); [Huawei Tech Cares](https://www.huawei.com/en/media-center/tech-cares/2025/transform-talks-tokyo-winners).
- General SA write-ups for AHC-type problems: [Minaiev](https://bminaiev.github.io/simulated-annealing), [Codeforces blog 141033](https://codeforces.com/blog/entry/141033), [Psyho thread](https://threadreaderapp.com/thread/1605570944537280512.html).

### Inferences
- Since the contest window is current (Dec 2026), post-contest Codeforces blog comments on [blog 159049](https://codeforces.com/blog/entry/159049) are the most likely place for top-solution summaries once it ends.

### Gaps
- Codeforces pages could not be fetched in this session (codeforces.com not in the sandbox's allowed hosts); comments with approach discussions, if any, were not read.
- Similar AHC problems (permutation + precedence + adjacency) were not specifically identified.
