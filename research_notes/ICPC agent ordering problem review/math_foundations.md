# Mathematical Foundations of the openJiuwen Agent-Ordering Problem (ICPC OC2 2026, Problem A)

Scope note: the model below is taken from sections 1-3 of `/home/user/ICPC-Online-Challenge-2-2026-/README.md`. Score formula there: `Points = 100 * (Q+G)/U * exp(-Cost/B) * exp(-0.002 E)`, where G = sum of adjacent S, E = sum of adjacent R, and Cost <= B is a hard constraint. Derivations marked "(derivation)" are my own algebra, checked against the README's Example 1. They are not quoted from a source.

Research-environment caveat: in this session WebFetch could not reach arxiv.org, uchile.cl or uni-osnabrueck.de (DNS blocked). So most citations below rest on search-result abstracts and snippets, not on full-text reads. Primary-paper details such as exact theorem numbering were not checked.

## 1. Token cost as single-machine scheduling (1||ΣwjCj, 1|prec|ΣwjCj)

### Takeaway
The token cost is, up to a constant that does not depend on the order, exactly the single-machine total weighted completion time. Each agent j becomes a job with processing time p_j = O_j and weight w_j = p_in_j. With no constraints, Smith's ratio rule (sort ascending by O_j / p_in_j) is optimal. With general precedence, the problem is strongly NP-hard. It is polynomial for series-parallel precedence (Lawler 1978). Sidney-decomposition-consistent orders are 2-approximations, and 2 is essentially the best possible ratio under a strengthened Unique Games Conjecture.

### Cited Findings
- Smith's rule (WSPT) solves 1||ΣwjCj by ordering jobs by p_j/w_j ascending (equivalently w_j/p_j descending). The standard proof is an adjacent pairwise interchange (exchange) argument. — [Dartmouth lecture 3 notes](https://cs.dartmouth.edu/~deepc/Courses/S09/Lectures/lecture3.pdf); [Columbia IEOR 4405 "simple dispatch" slides](https://www1.columbia.edu/~cs2035/courses/ieor4405.S16/simple_dispatch.pdf); [Wikipedia: Single-machine scheduling](https://en.wikipedia.org/wiki/Single-machine_scheduling)
- With unit weights, Smith's rule specializes to SPT. Smith's ratio rule is also optimal for the preemptive version. — [Elements of Scheduling (Lenstra & Shmoys, arXiv 2001.06005)](https://arxiv.org/pdf/2001.06005)
- 1|prec|ΣwjCj is strongly NP-hard (Lawler 1978; Lenstra & Rinnooy Kan 1978). — [Correa & Schulz 2005, "Single-machine scheduling with precedence constraints", Math. Oper. Res.](https://www.dii.uchile.cl/~jcorrea/papers/Journals/CS2005.pdf); [Goemans & Williamson 2000, Two-dimensional Gantt charts](https://klein.mit.edu/~goemans/PAPERS/GoemansWilliamson-2000-TwoDimensionalGanttCharts.pdf)
- Lawler (1978) gave an O(n log n) algorithm for 1|prec|ΣwjCj when the precedence constraints are series-parallel. — [Correa & Schulz 2005](https://www.dii.uchile.cl/~jcorrea/papers/Journals/CS2005.pdf); [arXiv 1510.04833, structure of precedence constraints and complexity](https://arxiv.org/pdf/1510.04833)
- Sidney (1975): every optimal schedule respects a Sidney decomposition. The decomposition is built by repeatedly taking an initial set (precedence-closed prefix) of maximum ratio ρ(A) = w(A)/p(A). Chekuri & Motwani and, independently, Margot, Queyranne & Wang showed that any schedule consistent with a Sidney decomposition is a 2-approximation. Correa & Schulz (2005) showed that all known 2-approximation algorithms are consistent with a Sidney decomposition. — [Correa & Schulz 2005](https://www.dii.uchile.cl/~jcorrea/papers/Journals/CS2005.pdf); [Margot, Queyranne & Wang, "Decompositions, Network Flows, and a Precedence Constrained Single-Machine Scheduling Problem", Oper. Res. 51(6) 2003](https://pubsonline.informs.org/doi/fpi/10.1287/opre.51.6.981.24912)
- Queyranne & Wang's LP formulation completely describes the scheduling polyhedron for series-parallel precedence. — [Goemans & Williamson 2000](https://klein.mit.edu/~goemans/PAPERS/GoemansWilliamson-2000-TwoDimensionalGanttCharts.pdf)
- Inapproximability:
  - Ambühl, Mastrolilli & Svensson (FOCS 2007) relate 1|prec|ΣwjCj to Vertex Cover and rule out a PTAS via Maximum Edge Biclique. — [FOCS'07 paper (EPFL copy)](https://theory.epfl.ch/osven/Ola%20Svensson_publications/focs07.pdf)
  - Bansal & Khot show that, under a stronger version of the Unique Games Conjecture, the problem is inapproximable within 2−ε. — [Bansal & Khot, "Optimal Long Code Test with One Free Bit" (IBM RC24848)](https://dominoweb.draco.res.ibm.com/reports/rc24848.pdf); [KTH follow-up paper](https://www.csc.kth.se/tcs/projects/publications/PPrecCmax.pdf)
- Potts' linear-ordering formulation uses δ_ij = 1 if i precedes j, with transitivity constraints δ_ij + δ_jk + δ_ki ≥ 1. It is central to the Vertex Cover connection and gives another 2-approximation. — [Correa & Schulz 2005](https://www.dii.uchile.cl/~jcorrea/papers/Journals/CS2005.pdf); [Chudak & Hochbaum](https://hochbaum.ieor.berkeley.edu/html/pub/chudak-hochbaum.pdf)
- With both release dates and precedence (1|r_j,prec|ΣwjCj), Skutella gives a √e/(√e−1) ≈ 2.542-approximation. — [arXiv 1603.04690](https://arxiv.org/pdf/1603.04690)

### Inferences
- **Exact reduction (derivation).**
  - Let S_j be agent j's start = Σ of O over earlier agents, and C_j = S_j + O_j. Then T_{pos(j)} = L0 + S_j.
  - So Cost = Σ_j p_in_j (L0 + S_j) + Σ_j p_out_j O_j = **Σ_j w_j C_j + K**, with w_j = p_in_j, p_j = O_j, and order-independent K = Σ_j [p_in_j (L0 − O_j) + p_out_j O_j].
  - Equivalently Cost = Cost_fixed + Σ_{i before j} O_i · p_in_j, which is the README's §3.2 form.
  - Check on Example 1 (order 2 1 3 4): ΣwC = 3·2 + 1·6 + 2·12 + 1·13 = 49 and K = 26 + 14 + 14 + 10 = 64, so Cost = 113. This matches the README.
- **Adjacent-swap delta (derivation).**
  - Take adjacent agents a then b. Swapping them to b then a changes only their mutual term: O_a·p_in_b becomes O_b·p_in_a.
  - So Δ = O_b·p_in_a − O_a·p_in_b. Putting a first is no worse iff O_a/p_in_a ≤ O_b/p_in_b. This is Smith's rule with ratio O/p_in, and it matches the README (Δ = O_y p_x − O_x p_y).
  - Agents with O_j = 0 have ratio 0. They never hurt successors, so they should go first in an unconstrained order. Note p_in ≥ 1, so there is no division by zero.
  - Example 2 check: ratios are 100, 0, 0, so agent 1 goes last. This matches the README.
- **Sidney ratio in problem terms.** For a precedence-closed prefix set A, ρ(A) = Σ_{j∈A} p_in_j / Σ_{j∈A} O_j. A prefix with O(A) = 0 has infinite ratio. Prefixes with high input price and short output should come first.
- **The cost term is a rank-one Linear Ordering Problem.** The pairwise "i before j" weights are c_ij = O_i·p_in_j, a product structure. That structure is why a sort (Smith) solves it, while a general LOP is NP-hard.
- **Position windows break pure Smith optimality.** Even with no precedence, adding position windows makes min-cost a 1|r_j,d̄_j|ΣwjCj-type problem in position space. Windows constrain positions, not times, and I found no source on its complexity (see Gaps).

### Gaps
- Could not open primary texts (Smith 1956; Sidney 1975; Lawler 1978) to quote exact theorem statements. Attributions come from secondary surveys (Correa & Schulz 2005; Goemans & Williamson 2000).
- No source found for the complexity of 1||ΣwjCj with *position* windows (as opposed to time windows). arXiv 1710.10904 gives an FPTAS for weighted completion time "with position constraint", but I could not read it to confirm its definition matches ours.

## 2. Adjacency terms as ATSP / Hamiltonian path, SOP and TSPTW

### Takeaway
The terms G (sum of S on consecutive pairs) and E (sum of R on consecutive pairs) are the arc weights of a directed Hamiltonian path. So maximizing G − λE is a max-weight asymmetric TSP-path problem, which is NP-hard. Adding the precedence DAG gives exactly the Sequential Ordering Problem (SOP), defined as the path version of precedence-constrained ATSP (Escudero 1988). Position windows are time windows with unit travel times. LKH-3 is a state-of-the-art heuristic that natively supports SOP and TSPTW.

### Cited Findings
- SOP = ATSP (path) with precedence constraints. Escudero (1988), "An inexact algorithm for the sequential ordering problem", EJOR 37(2):236-249, uses an assignment-problem-based heuristic repaired to feasibility. — [IDEAS/RePEc record](https://ideas.repec.org/a/eee/ejores/v37y1988i2p236-249.html); [UCM record](https://produccioncientifica.ucm.es/documentos/6220ae3fedbb7d3c7e8b97a6?lang=fr)
- Ascheuer, Escudero, Grötschel & Stoer, "A cutting plane approach to the sequential ordering problem (with applications to job scheduling in manufacturing)", SIAM J. Optim. 3 (1993). — [ZIB OPUS record](https://opus4.kobv.de/opus4-zib/frontdoor/index/index/docId/3075)
- Escudero & Sciomachen (1990) treated an SOP with time windows and precedence relationships. Other work defines SOP variants with release dates and deadlines per node. — [ZIB bib list](https://www.zib.de/groetschel/pubnew/bibs/ascheuerescuderogroetscheletal1993.bib.txt)
- Helsgaun's LKH-3 extends LKH to constrained TSP and vehicle-routing variants, including SOP (2017 Roskilde University technical report, "An extension of the Lin-Kernighan-Helsgaun TSP solver for constrained traveling salesman and vehicle routing problems"). It handles about 40 variants and is described as one of the strongest SOP heuristics. — [Reinforced LKH paper, arXiv 2207.03876](https://arxiv.org/pdf/2207.03876v2.pdf); [parallel B&B SOP paper (NSF PAR)](https://par.nsf.gov/servlets/purl/10463085); [LKH3 GitHub mirror](https://github.com/c4v4/LKH3)
- Tree-search / B&B literature on SOP. — [Tree search algorithms for the SOP (arXiv 1911.12427)](https://ar5iv.arxiv.org/html/1911.12427)
- Max-ATSP: Kaplan, Lewenstein, Shafrir & Sviridenko (JACM 2005) give a 2/3-approximation by decomposing two cycle covers. A plain max-weight cycle cover gives only 1/2 because of 2-cycles. A max-weight cycle cover without 2-cycles is APX-hard to find. — [BIU record](https://cris.biu.ac.il/en/publications/approximation-algorithms-for-asymmetric-tsp-by-decomposing-direct-9/); [Dagstuhl paper](https://drops.dagstuhl.de/opus/volltexte/2012/3412/pdf/28.pdf)
- Feige & Singh reduce asymmetric TSP *path* to ATSP for the minimization side. — [Feige & Singh, ATSPP](https://www.wisdom.weizmann.ac.il/~feige/Microsoft0407/ATSPP.pdf)

### Inferences
- **Edge-weight linearization (derivation).** Around the current solution, ΔlnPoints ≈ ΔG/(Q+G) − ΔCost/B − 0.002ΔE.
  - So the adjacency part behaves like an ATSP-path arc weight w_ij = S_ij/(Q+G) − 0.002·R_ij.
  - The cost part is not an arc term. It is a "before" (LOP) term, so standard TSP moves (2-opt, Or-opt) change Cost non-locally. Every agent jumped over contributes an O·p_in term.
  - The README's O(1) per-step accumulation for insertion moves follows directly from the pairwise form.
- **Why position windows differ from TSPTW (inference).**
  - In TSPTW, "time" depends on travel times. Feasibility alone is strongly NP-hard in general (Savelsbergh 1985, not verified here).
  - Here, "time" = position, and every arc takes exactly one unit. Position windows are therefore unit-travel-time windows, and feasibility becomes polynomial (section 3).
  - To use LKH-3's TSPTW/SOP code for this model, one would encode unit service/travel time separately from the S/R objective. I did not verify whether LKH-3 supports such a separate time matrix (see Gaps).
- **Combined objective is a QAP special case (inference).** Both the linear ordering term and the Hamiltonian-path term are expressible as Koopmans–Beckmann QAP objectives over the agent-to-position permutation:
  - flow = adjacency / precedence pattern on positions;
  - distance = S, R, or O·p_in.
  - So the full problem is a constrained QAP. This is mainly of theoretical interest; QAP bounds (Gilmore–Lawler) are weak at N = 500.

### Gaps
- Could not fetch Helsgaun's LKH-3 report to confirm exact SOP/TSPTW input formats or whether position windows can be encoded directly.
- No source checked for the TSPTW feasibility NP-hardness (Savelsbergh 1985); stated from background knowledge.

## 3. Feasibility: DAG precedence plus position intervals

### Takeaway
Finding any permutation that satisfies precedence and position windows is polynomial. It is the single-machine unit-time problem 1|prec, r_j, p_j=1|L_max (deadline-feasibility version) with integer releases l_j and deadlines r_j. Tighten windows along DAG edges (l_v ≥ l_u + 1, r_u ≤ r_v − 1) in topological and reverse-topological order, then run EDF: at each position, take the released job with the smallest deadline. This builds a feasible order whenever one exists. Without precedence, feasibility is exactly Hall's condition on a convex bipartite graph (Glover 1967). The Garey–Johnson counting propagation is valid but only needed for the two-processor case.

### Cited Findings
- Glover (1967), "Maximum matching in a convex bipartite graph", Naval Res. Logist. Q. 14:313-316. A greedy rule processing positions in order, matching each to the available interval ending earliest, finds a maximum matching. Lipski & Preparata implement it in O(m + n log log n). — [IDEAS record](https://ideas.repec.org/a/wly/navlog/v14y1967i3p313-316.html); [Wikipedia: Convex bipartite graph](https://en.wikipedia.org/wiki/Convex_bipartite_graph); [Lipski & Preparata report (CORE)](https://core.ac.uk/download/158320159.pdf)
- Garey & Johnson (1977), "Two-processor scheduling with start-times and deadlines", SIAM J. Comput. 6(3):416-426. Gives an O(n³) algorithm that constructs a feasible schedule of unit-time tasks with precedence, start times and deadlines on **two** processors whenever one exists. Related: Garey & Johnson (1976), J. ACM 23(3):461-467, on nonuniform deadlines on two processors. — [SIAM DOI page](https://epubs.siam.org/doi/10.1137/0206029); [dblp](https://dblp.uni-trier.de/rec/journals/jacm/GareyJ76b.html)
- Baker, Lawler, Lenstra & Rinnooy Kan (1983), "Preemptive scheduling of a single machine to minimize maximum cost subject to release dates and precedence constraints", Oper. Res. 31(2):381-386. It gives a polynomial (O(n²)) algorithm for 1|prec, r_j, pmtn|f_max. — [INFORMS](https://pubsonline.informs.org/doi/10.1287/opre.31.2.381); [CWI preprint](https://ir.cwi.nl/pub/9641)
- Lawler (1973), "Optimal sequencing of a single machine subject to precedence constraints", Management Sci. 19(5):544-546. It gives an efficient procedure for 1|prec|f_max with monotone costs. — [IDEAS record](https://ideas.repec.org/a/inm/ormnsc/v19y1973i5p544-546.html)

### Inferences
- **Mapping (derivation).** Position k = unit time slot [k−1, k]. Agent i is a unit job with release l_i − 1 and deadline r_i. "Every slot 1..N must be filled" is automatic: N unit jobs with all deadlines ≤ N fill N slots with no idle time.
- **Why simple tightening + EDF is exact on one machine (proof sketch, my own).**
  1. Tightening is sound: any feasible order has pos(u) < pos(v), so pos(v) ≥ l_u + 1 and pos(u) ≤ r_v − 1.
  2. After tightening, u → v implies l_u < l_v and r_u < r_v strictly (transitively, for all ancestor pairs).
  3. Run EDF that ignores precedence: at slot k, among unscheduled jobs with l ≤ k, pick the one with minimum r. Unit-time EDF with integer releases is optimal for 1|r_j,p_j=1|L_max (Jackson/Horn-type exchange). So it finds a window-feasible order iff one exists.
  4. That order automatically respects precedence. If v is picked while its predecessor u is unscheduled, then l_u < l_v ≤ k, so u is available, and r_u < r_v, so EDF would have picked u. Contradiction (ties broken by topological index for safety).
  5. Hence the combined feasibility problem is solvable in O(N log N + M) after an O(N + M) propagation. This is the unit-time special case of the Baker et al. / Lawler polynomial results.
- **Hall's condition (derivation).** Without precedence, a feasible assignment exists iff for every interval [a, b], |{i : [l_i, r_i] ⊆ [a, b]}| ≤ b − a + 1. With precedence, the same condition applied to the *tightened* windows is necessary and sufficient, by the argument above.
- **On the README's Step 1.**
  - The ancestor/descendant counting rule (l_u ≥ a + #{ancestors with l ≥ a}, and symmetrically for r) is a valid Garey–Johnson-style tightening. It can only strengthen bounds.
  - For a single machine, though, simple edge-wise propagation already makes EDF exact. The counting rule is unnecessary for feasibility.
  - It may still help as stronger pruning in local search, because it narrows the windows used for O(1) move checks.
- **Ancestor/descendant counts give quick valid bounds (derivation).** pos(i) ≥ 1 + |anc(i)| and pos(i) ≤ N − |desc(i)|. These are special cases of the counting tightening.
- **Safe greedy choices.** The README's "slack-aware cost-greedy EDF" is a standard idea: maintain Hall slack per deadline and pick any job that does not violate it. It lets a heuristic (e.g. Smith-ratio order) choose among safe jobs while keeping feasibility guaranteed. Its correctness follows from the Hall condition, not from a specific paper I found.

### Gaps
- I did not find a source that explicitly states "1|prec, r_j, p_j=1|L_max is polynomial via modified release/due dates + EDF". The argument above is my own proof sketch, consistent with Baker et al. (1983) for the preemptive case: with unit jobs and integer data, preemption gives no advantage. A check against Brucker's *Scheduling Algorithms* or the Brucker–Knust complexity tables (host blocked in this session) is recommended.

## 4. Budget constraint: lower bounds, Lagrangian / penalty handling

### Takeaway
Cost ≤ B is a single knapsack-like side constraint on an order. The unconstrained Smith order gives an exact lower bound on Cost for any order (Cost_Smith ≤ Cost(π)), and hence an upper bound e^{-Cost_Smith/B} on the cost factor. Minimizing Cost under precedence alone is NP-hard, so exact min-cost feasibility checks are not available in general. Standard handling is Lagrangian relaxation or penalty of the budget, as for resource-constrained shortest path.

### Cited Findings
- Adding one resource/budget constraint to a path problem makes it NP-hard. The standard approach prices the resource with a multiplier, solves the unconstrained problem, and updates the multiplier by subgradient steps (multiplier ≥ 0, subgradient = resource use − limit). This yields lower bounds and, combined with enumeration, closes gaps. — [Carlyle, Royset & Wood, "Lagrangian relaxation and enumeration for solving constrained shortest-path problems"](https://faculty.nps.edu/mcarlyle/docs/CarlyleRoysetWoodCSP.pdf); [Lehigh IE411 Lecture 22](https://coral.ise.lehigh.edu/~ted/files/ie411/lectures-python/Lecture22.pdf); [Beasley & Christofides 1989, Networks](https://people.brunel.ac.uk/~mastjjb/jeb/abstracts/networks89.html); [Fisher 1985, "An applications oriented guide to Lagrangian relaxation"](https://www.cs.uleth.ca/~benkoczi/OR/read/lagrange-relax-introduct-fisher85.pdf)
- 1|prec|ΣwjCj (minimum cost under precedence) is strongly NP-hard, with 2-approximations via Sidney decomposition. — [Correa & Schulz 2005](https://www.dii.uchile.cl/~jcorrea/papers/Journals/CS2005.pdf)

### Inferences
- **When exact min-cost is available (derivation).**
  - (a) No precedence and trivial windows: Smith's sort, O(N log N).
  - (b) Series-parallel precedence and trivial windows: Lawler 1978.
  - Otherwise there is no exact polynomial method. The Smith order (ignoring constraints) and Sidney/LP relaxations give lower bounds.
- **Budget-feasibility heuristics (inference).**
  - Minimizing Cost subject to precedence + windows is the phase-1 problem.
  - Because the contest guarantees a feasible order exists, a Smith-ratio-guided safe-EDF followed by cost-only local search (adjacent swaps with Δ = O_b p_a − O_a p_b) is well founded. Any adjacent swap that reduces a Smith inversion and respects constraints strictly helps.
  - A Sidney-consistent order respecting windows is a natural seed.
- **The budget is already softly priced in the score (derivation).** Points contains e^{-Cost/B}, so in log space the cost term has fixed Lagrange-like weight 1/B. A separate multiplier is only needed to enforce the hard Cost ≤ B boundary, e.g. by a penalty that activates near B. For any feasible order, the cost factor lies in [e^{-1}, 1].

### Gaps
- No source found that specifically studies weighted completion time with a budget on an order that also carries a TSP objective. The combination appears to be contest-specific.

## 5. Overall complexity, LOP/QAP connections, and upper bounds

### Takeaway
The full problem is NP-hard: with B = ∞, trivial windows and S = 0, minimizing E alone is a min-weight ATSP-path problem, and Hamiltonian path reduces to it. It combines a rank-one LOP (cost), an ATSP path (S, R) and SOP-style precedence. Useful instance-specific upper bounds on Points come from optimizing each factor separately: max-weight assignment / cycle-cover bounds for G, min bounds for E, and Smith's rule for Cost.

### Cited Findings
- Linear Ordering Problem: profit determined by pairs where u precedes v. It is related to scheduling and layout. Potts' formulation of 1|prec|ΣwjCj is a linear-ordering formulation. — [Correa & Schulz 2005](https://www.dii.uchile.cl/~jcorrea/papers/Journals/CS2005.pdf); [Chudak & Hochbaum](https://hochbaum.ieor.berkeley.edu/html/pub/chudak-hochbaum.pdf)
- Max-weight cycle covers are polynomial (assignment problem) and give 1/2-approximations and upper bounds for Max-ATSP. KLSS improve this to 2/3. — [BIU record of KLSS JACM 2005](https://cris.biu.ac.il/en/publications/approximation-algorithms-for-asymmetric-tsp-by-decomposing-direct-9/)
- Escudero's SOP heuristic starts from the assignment-problem relaxation. — [IDEAS](https://ideas.repec.org/a/eee/ejores/v37y1988i2p236-249.html)

### Inferences
- **Upper bound on the score (derivation).** Points ≤ 100 · (Q + G_max)/U · e^{−Cost_LB/B} · e^{−0.002 E_LB}. This holds for any G_max ≥ max G, Cost_LB ≤ min Cost and E_LB ≤ min E, because each factor is maximized separately.
  - **G bound via path-to-cycle reduction.** Add a dummy node 0 with S_{0j} = S_{j0} = 0. Hamiltonian paths on N nodes then become Hamiltonian cycles on N+1 nodes with the same weight. The max-weight assignment (cycle cover) on the (N+1)×(N+1) matrix, with no self-loops, upper-bounds G. It costs O(N³) with the Hungarian algorithm, fine for N = 500.
  - **Cheaper G bounds.** Σ over the top N−1 row maxima, or min(Σ row maxima, Σ column maxima) minus the smallest one.
  - **E bound.** The analogous min-weight assignment lower-bounds E.
  - **Cost bound.** Cost_Smith lower-bounds Cost.
  - **Tighter bounds.** Respecting precedence would require SOP relaxations. Ascheuer et al. 1993 give cutting planes.
- **Log transform (derivation).** ln Points = ln 100 − ln U + ln(Q + G) − Cost/B − 0.002E.
  - Risk already appears inside an exponential, so there is **no** product of (1 − R) terms. After the log, E and Cost are linear.
  - The only nonlinearity is the concave ln(Q + G). Maximizing ln(Q+G) − (linear) is a concave-plus-linear objective. A Dinkelbach/Frank–Wolfe-style scheme can solve a sequence of linear ATSP/LOP problems with weight 1/(Q + G_current) on S. This is a fixed-point iteration whose stationary points satisfy first-order optimality.
  - Since Q is constant and usually comparable to 100(N−1)·(typical S/100), the ln term is close to linear over the range local search explores.
- **Scale comparison for the three families (derivation from formula).**
  - The risk factor ranges over [e^{−0.998}, 1] at N = 500.
  - The cost factor ranges over [e^{−1}, 1] when feasible.
  - The quality factor can range widely with G.
  - Each factor can therefore shift the score by up to about 2.7×, which matches the README's framing.

### Gaps
- No literature found on exactly this coupled LOP + ATSP-path + windows + budget model. It appears to be a contest-designed hybrid. The QAP framing is my inference, not from a fetched source.
- Did not verify the published complexity of the Hamiltonian-path-to-ATSP-path reduction beyond standard background (Garey & Johnson's *Computers and Intractability*, problem GT39, not fetched).
