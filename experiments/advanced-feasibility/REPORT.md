# Advanced feasibility and budget optimisation: technical report (Agent 1)

Baseline: `c34e471`. Branch: `optimization/advanced-feasibility`. Scope: `namespace fb` of
`solver-merged/main.cpp`. The annealing phase (`namespace an`), the scorer and the input/output
format are unchanged.

## 0. Summary

| | baseline c34e471 | candidate |
|---|---|---|
| Independent tight set (16 × 3 seeds) | 45/48 | **48/48** |
| Earlier ultratight set (48 × 3 seeds) | 131/144 | **137/144** |
| Fresh unseen seeds (70 × 3 seeds) | 207/210 | **210/210** |
| ID-permuted copies (26 × 3 seeds) | 76/78 | **78/78** |
| Adversarial suites of the verification branch (60 × 3 seeds) | 180/180, 4651.38 pts | 180/180, **4653.29 pts** |
| B = exact minimum cost (60), N sweep (36), samples (2) | 98/98 | 98/98 |
| Dense DAGs, M = 5000 (10 × 3 seeds) | 30/30 | 30/30 |
| Release suite (200, evaluator seeds) | 200/200, 9243.48 pts | 200/200, 9243.61 pts |
| Max wall time over all runs | 4.422 s | 4.422 s |
| Front-end time on the adversarial suites, mean / max | 0.266 s / 4.053 s | **0.039 s / 0.448 s** |

"Candidate" is the committed solver. Section 6 explains which build each row was measured with.
Rows measured on an earlier build are covered by checks showing the committed solver behaves
identically on those instances. Validity is always the unmodified scorer's verdict.

Three changes are promoted:

1. **Exact Sidney closure greedy (Experiment A).** The closure constructor picks each target
   group as the exact minimum-ratio ancestor-closed set of the unplaced agents. It finds the set
   by Dinkelbach iteration over max-weight closure, solved by min cut. The old target was
   A(v) = unplaced ancestors of v plus one level of ratio-lowering ready successors. That
   estimate missed readers unlocked by other readers, so whole groups were scheduled in the wrong
   order. This is the root cause of the deepunlock failure. The new constructor is also 20–50×
   faster on dense DAGs (M = 5000).
2. **Adaptive kick schedule in the cost ILS (Experiment D).** The number of random kicks grows by 2
   when the repair falls back to the incumbent's cost, shrinks by 2 when it lands in a different
   basin, and resets on a new cheapest order. The baseline loop returned to the incumbent in
   93–99 % of rounds on the stuck instances.
3. **A portfolio of target rules (sections 6.4–6.5).** Windows are outside Sidney's theory, and
   on two instance patterns the exact target is worse than the older rules.
   - If the exact-Sidney construction leaves no feasible order, the closure constructor runs
     once more with the fixpoint extension rule. On the adversarial `overlap_prereq` instances
     the exact target builds an order 13 % over B, and the fixpoint rule one under B.
   - The cost ILS's noisy restarts alternate the exact rule with the one-level rule of c34e471.
     On a random-structure ultratight instance one-level restarts reach B, while exact-rule
     restarts stall at 0.35 %.

   Both were found after the experiments: the first with the verification branch's adversarial
   generator, the second from a paired validity loss in the 3-seed ultratight run.

Experiment B (targeted slot sets) and Experiment C (elite pool, path relinking, window rebuild) were
built, tested and **rejected**. So was a Balas–Simonetti DP neighbourhood. Their code is kept in
`main_experimental.cpp` and their numbers are in sections 4–5.

## 1. Reproduction of the confirmed failure

```
python3 reviews/tests/gen_stress.py deepunlock 500 7 > deep.in
MERGED_LOG=1 MERGED_SEED=1 ./baseline < deep.in > deep.out
```

The run reproduced the reported numbers exactly: B = 2,818,833,801,449, cost = 2,826,238,548,032,
excess 7,404,746,583 (0.2627 %), 4.40 s, score 0. The baseline benchmark over the full corpus
(section 6) also reproduced the recorded 45/48 on the independent tight set.

## 2. Instrumentation and diagnosis

New stderr instrumentation is env-gated and costs nothing when off:
- `FB_TRACE` logs every construction and every new cheapest order with time and excess;
  `FB_TRACE=2` logs every repair.
- `FB_STATS` prints one line: ILS rounds, ILS time, distinct local minima (order hashes), rounds
  that returned to the incumbent, flows, slot-DP calls and wins, cheapest excess.
- `FB_CGBENCH` compares construction cost and time only. `FB_COSTMIN` probes cost minimisation.

**deepunlock-500-7 under the baseline (seed 1):**

| t (s) | source | excess over B |
|---|---|---|
| 0.016 | edf | 46.25 % |
| 0.016 | edf-smith | 44.59 % |
| 0.022 | greedy-edf-tail | 4.55 % |
| 0.034 | greedy-noprune | 1.58 % |
| 0.053 | first repair | **0.2633 %** |
| 0.124 | closure-edf-tail | 1.73 % |
| 0.168 | closure-noprune | 0.638 % |
| 0.536 | ILS repair (last improvement) | 0.2627 % |

After 0.05 s the ILS ran 195 repair rounds in about 4 s. Every one of them ended at 0.2627–0.5022 %
(median 0.2627 %). The search sat in one basin for 4 s.

**Structure.** The generator plants 27 groups (a hub chain followed by its readers), sorted by
aggregate O/W, and adds 240 cross-group and extra intra-group arcs plus windows on 158 agents.
Mapping each order back to the planted groups:

```
planted          0Hx2 0rx23 1Hx2 1rx23 2Hx2 2rx18 3Hx3 3rx24 4Hx3 4rx21 5Hx3 5rx21 ...
closure-noprune  0Hx2 0rx23 1Hx2 1rx23 2Hx2 2rx18 5Hx3 5rx4 3H 5rx6 3Hx2 3r 5rx4 ...   (5 before 3, 4)
final (0.263 %)  0Hx2 0rx21 2Hx2 2rx12 1Hx2 1rx4 2r 1rx4 2r ... 12H 13Hx5 13rx13 12H ... (1<->2, 12<->13)
```

Every construction and the final order fail the same way: whole groups in the wrong order.
Fixing that needs a coordinated move of 20–50 agents. No repair neighbourhood can make it:
block moves have length ≤ 4, the window DP spans 12 slots and the slot DP 13.

**Root cause.** For each v, the closure target used A(v) = (unplaced ancestors of v) ∪ {v},
extended by *one level* of ready successors that lower O(A)/W(A). Readers that become ready only
after other readers (reader→reader arcs are among the extra arcs) were never added. A group's
density was therefore underestimated, and the greedy picked group 5 before groups 3 and 4. The
windows then forced 3 and 4 to interleave with 5. Repeating the extension to a fixpoint (mode 1)
fixes this instance: the closure constructor alone returns an order of cost exactly B (excess
0.0000 %) in 0.03 s.

## 3. Experiment A: unlock-aware group construction

### 3.1 Mathematics

Write the variable cost as C_var = Σ_{i before j} o_i w_j = Σ_j w_j S_j, where S_j is the start
time of j when job i takes o_i time units. Without windows this is 1|prec|Σ w_j C_j, up to the
constant Σ w_j o_j.

- **Smith (1956).** Without precedence, ascending o/w is optimal. The adjacent block exchange
  A M → M A changes cost by O(M)W(A) − O(A)W(M).
- **Sidney (1975).** Let ρ(S) = O(S)/W(S). A ratio-minimal initial (ancestor-closed) set S* can
  be scheduled first in some optimal schedule. Repeating on the remainder gives the Sidney
  decomposition. Some optimal schedule is consistent with every Sidney decomposition, and every
  consistent schedule is a 2-approximation (Chekuri–Motwani 1999; Margot–Queyranne–Wang 2003;
  Correa–Schulz 2005).
- **Max-weight closure (Picard 1976) and parametric min cut (Lawler 1978; Gallo–Grigoriadis–Tarjan
  1989).** For λ = a/b, give agent i the weight a·w_i − b·o_i. Some closed set has ρ(S) < λ iff
  the maximum-weight closure has positive value. The closure is the source side of a min s-t
  cut: s → i with capacity weight_i if positive, i → t with capacity −weight_i if negative, and
  v → u with infinite capacity for every arc u → v.
- **Dinkelbach (1967).** Start λ_0 at the best ready singleton. Set λ_{t+1} = ρ(S_t), where S_t
  is the maximal closure at λ_t. Stop when no closure has positive value. λ never increases, and
  convergence is superlinear (2–5 cuts per module in practice). The arithmetic is exact int64
  (weights ≤ 2.5·10^11, sums ≤ 1.3·10^14) with `__int128` comparisons. Taking the source side of
  the final residual graph gives the inclusion-minimal optimal set, i.e. the finest module.

Precedence among unplaced agents needs only the direct arcs. The placed prefix is always
ancestor-closed, so any unplaced ancestor is reached through unplaced agents. Shared
prerequisites are counted once because S is a set. Competing prerequisite chains are compared
inside one cut. **Position windows are outside Sidney's theory**, so the result is a
heuristic. Feasibility is still guaranteed as before by the saturated-deadline filter and the
EDF prefix oracle.

### 3.2 Implementation (`chooseTarget`, `sidneyRefine`, `mcf::`)

- Dinic max flow on at most N + 2 nodes and M + N arcs. Residual arcs are collected once per
  Dinkelbach call.
- New work-clock category `WK_FLOW` at 8 ns per unit. Measured: 5.7–7.7 ns per unit where flows
  dominate (`FB_FLOWCAL`).
- The four modes stay available for ablation through `FB_CG`.
- Noisy restarts perturb O by a per-call factor U(1 ± noise) before the cut.

### 3.3 Results

Construction only (`FB_CGBENCH`, 141 instances: it, fresh, sweep N = 200/500, ut). Times were
measured under load.

| target rule | feasible straight from construction | feasible after one costRepair | total time | max time |
|---|---|---|---|---|
| 0: one-level greedy (baseline) | 98 | 129 | 4.74 s | 0.50 s |
| 1: fixpoint extension | 114 | 131 | 13.30 s | 1.23 s |
| **2: exact Sidney** | **114** | **133** | **2.85 s** | 0.32 s |
| 3: fixpoint + exact refinement | 114 | 131 | 13.52 s | 1.16 s |

Dense DAGs (`solver-budget/gen.py N=500 --edges 5000`), closure construction time:

| family | mode 0 | mode 2 | same order cost |
|---|---|---|---|
| cost | 0.553 s | 0.023 s | yes |
| mixed | 1.484 s | 0.028 s | yes |
| unlock | 0.087 s | 0.010 s | yes |

The closure constructor runs at the start of every instance, including ones that are already
feasible. On dense graphs the baseline spent up to about 1.5 s of the annealing budget there.

Full runs, hard subset (17 instances × 3 seeds):

| set | A0 (baseline rule) | A1 | **A2** | A3 |
|---|---|---|---|---|
| fresh deepunlock (6) | 3 | 6 | 6 | 6 |
| it deepunlock-500-7 (3) | 0 | 3 | 3 | 3 |
| ID-permuted (9) | 7 | 9 | 9 | 9 |
| hard ultratight (33) | 20 | 20 | 20 | 18 |

**A2 is selected.** It is exact, it is the fastest, and its 90th-percentile time to first feasible
is the best. A1 is a valid cheaper fallback, but it is 4.7× slower in total.

## 4. Experiment B: targeted exact repair

`targetedSlotDP` feeds the unchanged `slotDP`, which already accounts for every exterior
interaction:
- kind 1 (inversion): the largest precedence-free O_x W_y − O_y W_x pair within 48 positions,
  best of 6 samples;
- kind 2 (chain): an agent, its ancestors within 48 positions, and the slots in front of them;
- kind 3 (hub): a high-O agent with descendants, and the slots after it;
- kind 4: a uniform mix of kinds 0–3.

Hard ultratight subset (11 × 3 seeds), with A2 construction:

| slot sets | random (A2) | inversion | chain | hub | mixed |
|---|---|---|---|---|---|
| valid | 20/33 | 12/33 | 10/33 | 16/33 | 21/33 |
| seeds 4–6 | 21/33 | | | | 17/33 |

Random sets win. A targeted set is dense in precedence-linked or window-pinned agents, so the DP
rarely finds a better assignment and the failure cap is reached sooner. Widths 8–15 were exposed
(`FB_SLOTK`) but not pursued once the kind comparison came back negative. **Not promoted.**

**Balas–Simonetti DP** (`bsnDP`, `FB_BSN=k`). This is the exact best order among all
permutations that keep r[i] before r[j] whenever j − i ≥ k. The state is the placed set inside
the 2k − 1 window around position p. The prefix output sum is a function of that state, so the
cost W_x(L0 + prefix O) is additive. Precedence and windows are checked per transition, and the
run time is O(N · C(2k−1, k−1) · k). On the stuck instances it improved a repaired local minimum
in 3 of about 900 calls (k = 5–8). **Not promoted.**

## 5. Experiments C and D: diversity and operator scheduling

**C: elite pool** (`FB_ILS=1/2`).
- Up to 8 repaired orders, kept apart by mean position displacement ≥ 0.5.
- Parent: the incumbent half the time, otherwise a random elite.
- Operators: baseline kick; forced noisy Sidney rebuild of a random 16–96 window; path relinking
  by legal insertions (best intermediate in the middle 20–80 % of the path); noisy exact-Sidney
  restart.
- **D (`FB_ILS=2`)** draws each operator with probability ∝ (reward + 1)/(seconds + 0.05), with a
  5 % floor. Reward is 1 for a new cheapest order and 0.25 for a new elite.

| hard ultratight, 6 seeds | A2 | C2 adaptive elite | C1 fixed mix | WR sweep (3 seeds) |
|---|---|---|---|---|
| valid | 41/66 | 40/66 | 17/33 | 16/33 |

The pool rarely diversifies on the stuck instances. On unlockhard-200-2, after 20 s, the pool still
holds one order: every repaired child is the incumbent or within displacement 0.5 of it, including
134 noisy restarts. **Not promoted.**

**D: kick schedule (`FB_VNS`).** The cheapest operator change is to adapt the kick strength of the
existing ILS, as in variable-neighbourhood shaking (Mladenović–Hansen 1997). On
tester-rand-200, distinct minima rose from 17 to 58 in 4 s, and returns to the incumbent fell
from 405 of 436 rounds to 189 of 361.

| schedule (64 tight instances × 3 seeds) | ut valid (144) | it valid (48) | points |
|---|---|---|---|
| baseline kicks (A2) | 131 | 48 | 3252.56 |
| V1: +2 on return, reset on improvement | 135 | 48 | 3280.06 |
| V3: cyclic +2, wrap at min(N/4, 40) | 134 | 48 | 3272.51 |
| **V4: +2 on return, −2 on a worse basin, reset on improvement** | **135** | **48** | **3282.50** |

V4 against A2: 4 runs gained, none lost (costhard-200-1 ×2, unlock-200-1, unlock-500-1). The
90th-percentile time to first feasible on ultratight fell from 2.82 s to 1.19 s. V4 is preferred
over V1 because it shrinks the kick on large instances, where small kicks are still productive.
At N = 500, a V1 seed on tester-rand-500 ended at 1.13 % against 0.17–0.34 % for A2. **Promoted.**

## 6. Final validation

Three builds appear below.
- **final** is A2 + V4, i.e. the committed solver run with `FB_CGFB=0 FB_RESTART=2`.
- **final2** adds the fixpoint fallback construction (section 6.4).
- **final3** adds the alternating restart rule (section 6.5). It is the committed solver.

The fallback runs only when no feasible order exists after the exact-Sidney construction. That
happens on 16 of the 528 corpus instances that have a feasible order: two adversarial
`overlap_prereq` instances and 14 ultratight ones. It never happens on the fresh, ID-permuted,
exact, sweep, dense or release instances. Where it does not run, final2 prints byte-identical
orders to final in deterministic mode (checked on 11 instances, five of them from the release
suite).

The restart rule of final3 can change a run only from the cost ILS's 100th round. In a
default-seed scan of all 528 instances, only two runs reach it, both ultratight. Final3 prints
byte-identical orders to final2 on runs that do not reach it (checked on 8 instances). Each
set's results therefore carry over to the later builds wherever the later change does not run.

All runs used 3 parallel jobs on a 4-core container, the default 4.4 s wall-clock limit, and
the unmodified `files/local_scorer.cpp`. The raw CSVs are in `results/`.

### 6.1 Full corpus, baseline vs final (290 runs: `it` × 3 seeds, the other sets × 1 seed)

| set | runs | valid base | valid final | points base | points final | paired diff ± se | max wall base / final |
|---|---|---|---|---|---|---|---|
| it (independent tight) | 48 | 45 | **48** | 1186.69 | 1221.50 | +34.82 ± 19.02 | 4.404 / 4.406 |
| ut (earlier ultratight) | 48 | 44 | **45** | 682.17 | 685.60 | +3.42 ± 3.57 | 4.406 / 4.405 |
| fresh | 70 | 69 | **70** | 1281.64 | 1293.35 | +11.71 ± 11.20 | 4.406 / 4.406 |
| perm (ID-permuted) | 26 | 26 | 26 | 513.88 | 513.61 | −0.27 ± 0.70 | 4.405 / 4.405 |
| exact (B = min cost) | 60 | 60 | 60 | 1111.87 | 1111.87 | 0.00 | 4.403 / 4.406 |
| sweep (N = 10..500) | 36 | 36 | 36 | 809.23 | 808.93 | −0.30 ± 0.45 | 4.405 / 4.405 |
| samples | 2 | 2 | 2 | 14.26 | 14.26 | 0.00 | 0.004 / 0.003 |
| **all** | 290 | 282 | **287** | 5599.74 | 5649.12 | **+49.38 ± 22.62** | |

Validity changes: deepunlock-500-7 (it) on all three seeds, fresh deepunlock-500-16 and
ultratight costhard-200-1 went from invalid to valid. No run went from valid to invalid. The
90th-percentile time to first feasible on ultratight fell from 3.51 s to 1.19 s.

Seeds 2 and 3 of fresh and perm (192 more runs): base 188/192, final **192/192**,
+45.20 ± 22.28 points. Fresh deepunlock-500-16 and the permuted deepunlock-500-7 gained validity
on both seeds, and nothing was lost. Over 3 seeds: fresh 207/210 → **210/210**, perm 76/78 →
**78/78**.

### 6.2 Tight sets with the committed solver (64 instances × 3 seeds)

| set | runs | valid base | valid final2 | valid final3 | points base | points final3 | final3 − base |
|---|---|---|---|---|---|---|---|
| it | 48 | 45 | 48 | **48** | 1186.69 | 1220.53 | +33.84 ± 19.13 |
| ut | 144 | 131 | 135 | **137** | 2029.48 | 2084.97 | +55.50 ± 32.38 |

The independent tight set is solved on every seed. Its acceptance target was "beyond 45/48",
with 48/48 as the stretch target. On ultratight, final3 gains 7 runs over the baseline and loses
one: tester-rand-200-1 seed 2. That instance is solved by chance on some seeds, by the
baseline on 2 of 9 seeds (2 and 6) and by final3 on 4 of 9 (1, 3, 4 and 7). Section 6.5 has the
details. Final2 against the experimental V4 build, which is the same code
without the fallback: 183/192 against 183/192 valid, with no validity changes. On `it`, where
the two builds behave identically, the points differ by −4.09 ± 1.54 between the two batches.
That is the batch-to-batch noise of the wall-clock annealing phase on this machine, and any
paired difference of that size between separate batches should be read as noise.

### 6.3 Ordinary instances

- **Release suite** (200 evaluator cases): base 200/200, 9243.48 points; final 200/200,
  9243.61 points (+0.13 ± 1.04). Max wall 4.407 / 4.408 s. Per family (base → final): cost
  864.55 → 864.53, gain 4163.50 → 4163.43, mixed 1660.58 → 1661.16, risk 2554.85 → 2554.49.
  The release suite always has a feasible order before the closure constructor runs, so neither
  the fallback nor the restart rule can run on it.
- **Dense DAGs** (N = 500, M = 5000, 5 families × 2 seeds × 3 seeds): 30/30 both,
  +0.02 ± 0.03 points. Front-end time fell from 0.413 s mean (1.512 s max) to 0.047 s mean
  (0.085 s max). That time now goes to the annealing phase.

### 6.4 Adversarial suites of the verification branch, and the fallback construction

The verification branch (`optimization/verification-and-integration`, its AUDIT_REPORT.md
section 5) reported two front-end weaknesses on its 20-family adversarial generator:
- the baseline closure constructor spent 1.70 s on `dense_closure` N = 500 after a feasible order
  already existed;
- on `weak_modules` (N = 100, 300) the front end found no feasible order, and the annealing phase
  rescued it at the end of the run.

The generator was run unchanged (`gen_adversarial.py build-suite`, suites `tight` and `fresh`).
All 60 budgets match its frozen manifest.

| suite | runs | valid base | valid final | valid final2 | points base | points final | points final2 | final2 − base |
|---|---|---|---|---|---|---|---|---|
| adv-tight (N = 100, 300) | 120 | 120 | 120 | 120 | 3220.81 | 3220.42 | 3221.49 | +0.68 ± 0.63 |
| adv-fresh (N = 500) | 60 | 60 | 60 | 60 | 1430.57 | 1429.47 | 1431.80 | +1.23 ± 0.83 |
| **all** | 180 | 180 | 180 | 180 | 4651.38 | 4649.89 | **4653.29** | **+1.91 ± 1.04** |

| | base | final | final2 |
|---|---|---|---|
| runs whose first feasible order came from the annealing phase | 9 | 2 | **0** |
| front-end time, mean / max | 0.266 / 4.053 s | 0.114 / 4.050 s | **0.039 / 0.448 s** |
| `dense_closure` N = 500, front-end time | 1.29–1.34 s | 0.061 s | 0.061 s |
| `weak_modules` N = 100 / 300 / 500, first feasible | 4.05–4.16 s (annealing) | 0.01–0.27 s (closure) | same as final |

Both reported weaknesses are fixed by Experiment A. The exact target is fast on dense graphs
and finds the multi-level modules. The same runs exposed a regression. On `overlap_prereq`
N = 300 the baseline's one-level target built a feasible order in 0.08–0.13 s. The exact target
built one 13 % over B, and the front end found a feasible order only at 3.9–4.1 s. Validity was
kept, but it cost about 0.5 points per run in annealing time.

Construction alone (`FB_CGBENCH`, prune on and off, then one costRepair) on the 60 adversarial
instances:

| target rule | feasible straight from construction | feasible after one costRepair |
|---|---|---|
| 0: one-level greedy (baseline) | 56 | 57 |
| **1: fixpoint extension** | **60** | **60** |
| 2: exact Sidney | 57 | 59 |
| 3: fixpoint + exact refinement | 57 | 59 |

The exact rule misses the three `overlap_prereq` instances. The baseline rule misses the three
`weak_modules` instances and `deep_unlock` N = 100. The fixpoint rule misses none. On the earlier
146-instance construction benchmark the fixpoint rule never rescued an instance the exact rule
missed. The fix is therefore a portfolio, not a switch. When no feasible order exists after the
exact-Sidney construction, `fb::run` builds once more with the fixpoint rule, within a quarter
of the remaining front-end time. `closureGreedy` without noise draws no random numbers, so
the rest of the run is unchanged whenever the fallback does not run.

Paired test on the 16 trigger instances × 6 seeds (final vs final2): 78/96 valid for both, with
no validity changes.
- adv `overlap_prereq` N = 300 and N = 500: +2.70 ± 0.36 and +2.60 ± 0.66 points over 6 runs each.
  Median time to first feasible fell from 4.07 s to 0.15 s (N = 300) and from 0.52 s to 0.38 s (N = 500).
- 14 ultratight instances: −0.03 ± 0.12 points.

**Promoted.** `FB_CGFB=0` turns it off. Final3 (section 6.5) behaves exactly like final2 on the
adversarial suites. No adversarial run enters the cost ILS: every run that needed repair was
feasible after the initial repair, with 0 ILS rounds (checked for seeds 1–3).

**Why the exact target fails there.** Sidney's theorem is about 1|prec|Σ w_j C_j without
windows. A minimum-ratio initial set can contain agents whose windows force agents outside the
set between its members. The constructor then cannot place the set contiguously, and the guard
moves the displaced agents to positions the Smith order would never choose. The fixpoint rule
grows the set one ready agent at a time from a single anchor. That keeps it close to agents that
are placeable now. This is an empirical observation on one family, not a proof.

### 6.5 Alternating restart rule (final3)

Section 6.2's 3-seed ultratight run showed one paired validity loss against the baseline:
tester-rand-200-1 on seed 2. The baseline solved it, and final2 stopped at 0.354 % over B.
Over all experiment logs the picture was consistent:
- one-level rule (A0): 0.012 %, solved, 0.021 %;
- fixpoint rule (A1): 0.021 %, 0.168 %, 0.021 %;
- exact rule (A2 and all later variants): 0.15–0.67 %.

The construction itself does not decide this instance. The closure orders are 5–8 % over B and
never the cheapest. What differs is the noisy closure restart that the cost ILS runs every 50
rounds, which uses the same target rule. In a seed-2 trace, a one-level restart plus repair
reached B at 1.71 s. With the exact rule, 303 ILS rounds and 6 restarts never left 0.354 %.

`FB_RESTART=<digits>` gives the cycle of target rules for the restarts (bounded by a quarter of the
remaining front-end time when the rule is not the exact one). Hard ultratight subset (11 × 3
seeds):

| restart rules | valid | points | paired diff vs exact only |
|---|---|---|---|
| exact only (`2`, final2) | 24/33 | 270.99 | |
| **exact, one-level (`20`)** | **26/33** | 298.22 | +27.23 ± 18.96 |
| exact, fixpoint (`21`) | 24/33 | 270.89 | −0.10 ± 0.12 |

`20` solved tester-rand-200-1 on seeds 1 and 3 (0.021 % on seed 2) and lost nothing. The first
restart, at round 50, keeps the exact rule, so any run that becomes feasible within 100 ILS
rounds behaves exactly as before. With the default seed only tester-rand-200-1 and
unlockhard-200-2 reach round 100.

Tight sets, 64 × 3 seeds, final2 vs final3: 185/192 against 183/192 valid, +27.34 ± 19.33 points (`it` +0.38 ± 2.07). tester-rand-200-1
gained seeds 1 and 3, and no run lost validity. The two instances that reach the
second restart, seeds 4–9: tester-rand-200-1 valid on seeds 4 and 7 (final2: none of
the six); unlockhard-200-2 unchanged at 0.157849 % on all six. **Promoted** as the default `FB_RESTART=20`.

### 6.6 Rejected late experiment: incremental window DP (`FB_INCR`)

At N = 500 a cost-ILS round takes about 55 ms, so only 60–80 rounds fit in the front-end time.
The profile under the baseline configuration: window DP 27–48 %, random slot DP 43–63 %,
costDescent about 3.5 %, closure construction 2–5 % of the front-end time. `FB_INCR=1` skips, in
a repair's first round, every 12-slot window whose agents and slots are identical to the kicked
incumbent's. That incumbent was already window-DP optimal, and the window DP ignores the
exterior. On tester-rand-500 it raised ILS rounds from 75 to 86 and skipped 38 % of window DPs.
On the 64 tight instances × 3 seeds it gave 183/192 against 183/192 valid, with no validity
changes, and −4.47 ± 1.68 points. That is within the batch noise of section 6.2. **Not
promoted**: no measurable benefit for the added code. The patch is kept as `incr_rejected.patch`.

## 7. Correctness checks

All checks used the final source unless noted. `files/local_scorer.cpp` is unchanged, and every
validity figure in this report comes from it.

| check | scope | result |
|---|---|---|
| Compiler warnings | `g++ -std=c++17 -O2 -Wall -Wextra` | none |
| `FB_NEWTEST` under ASan + UBSan: exact Sidney set vs brute force over all closed subsets, and validity of noisy closure orders | 60 instances, N = 10–18, B = exact minimum cost | 0 mismatches, 0 sanitizer findings |
| `SB_SELFTEST` (EDF oracle, bound, slack filter), ASan + UBSan | both samples | 0 mismatches |
| `SB_MOVETEST` (fb move deltas and DP legality), ASan + UBSan | N = 10, 100, 200, 500 | 0 bad of 27,806 moves |
| `ANNEAL_SELFTEST` (an move deltas), ASan + UBSan | N = 10, 100, 200, 500 | 0 delta mismatches, 0 false illegal |
| Full runs under ASan + UBSan (`MERGED_TL=1.5`, before the fallback) | 29 instances: samples, all 16 `it`, dense, fresh, exact, sweep, two ultratight | rc 0, 0 findings |
| Full runs under ASan + UBSan (`MERGED_TL=2.0`, final source) | 8 instances: 6 where the fallback runs, `overlap_prereq` N = 100, `weak_modules` N = 500 | rc 0, 0 findings |
| Deterministic mode, two runs each (`detcheck.py`) | 14 instances (final2): it, ultratight, dense, fresh, adversarial, release, sample, exact | 14/14 identical and valid; wall 0.002–3.92 s; peak RSS ≤ 13.9 MB |
| Full run under ASan + UBSan, alternating-restart path (`MERGED_TL=20`) | tester-rand-200-1 (two one-level restarts ran) | rc 0, 0 findings, valid |
| final2 vs final, deterministic mode | 11 instances where the fallback does not run | byte-identical |
| final3 vs final2, deterministic mode | 8 instances that do not reach the second ILS restart | byte-identical |
| Deterministic mode with final3, two runs each | 4 instances including the restart path | 4/4 identical; wall ≤ 4.55 s (work-clock limit plus safety stop) |
| Experimental vs production build, same switches | 4 instances | byte-identical |
| ID relabelling (`permute_ids.py`) | 26 instances × 3 seeds | 78/78 valid; the permutation preserves cost and validity (checked) |
| Time limit | every run in `results/` (4,237 runs, all builds and variants) | max 4.422 s; exit code 0 in every run |

Under ASan the solver runs about 10× slower, so validity in the sanitizer rows says nothing
about solution quality. Those rows check memory and undefined-behaviour safety only.

## 8. Remaining failures

Two instances in the corpus remain unsolved by every build and seed, and a third is solved on
fewer than half the seeds. All three are earlier ultratight instances whose budget came from a
single longer cost-minimisation run, not from a planted order.

**unlockhard-200-2** stops at 0.157849 % over B on every seed, every variant and also in 20 s runs.
- 50 agents have windows of width ≤ 6, some of width 0. They act as anchored segments.
- Against the certificate the final order has mean displacement 1.82, Kendall distance 280, and
  62 agents moved.
- In essence, two low-ratio agents with no predecessors sit at the front, while two readers sit
  far from the agents that unlock them. In the certificate each reader follows its key directly.
- Moving them means passing anchored agents. The path-relinking walk from the final order to the
  certificate (Experiment C) has a barrier of 1.79 % over B, and some of the insertions on the
  way are blocked by windows.
- None of the local neighbourhoods tried here crosses a barrier that high: block moves ≤ 4,
  window DP 12, slot DP 13, Balas–Simonetti k ≤ 8, and noisy rebuilds of 16–96 positions.

**tester-rand-200-1** is solved on 4 of 9 seeds by final3 (baseline 2 of 9). The other seeds
stop at 0.02–0.13 % over B. **tester-rand-500-1** stops at 0.17–0.47 % over B on every seed.
Both budgets came from a lucky 10 s run. The test report notes that 20 s runs of the same solver also
failed. At N = 500 the cost ILS manages only 60–80 rounds in the front-end time. The incremental
skip of section 6.6 added about 15 % more rounds without a validity change.

**Directions not tried, in order of expected value:**
1. A window-aware Sidney decomposition. Treat agents with windows of width ≤ k as fixed anchors
   and decompose each gap between anchors separately. This attacks the failure mode of both
   unlockhard-200-2 and the `overlap_prereq` regression of section 6.4.
2. An exact polish for N ≤ 200: a time-indexed or positional MIP warm-started from the
   cheapest order, or a Lagrangian bound to prove that some ultratight budgets are infeasible
   for practical purposes.
3. Cheaper ILS rounds at N = 500 through delta evaluation inside the random slot DP, which takes
   43–63 % of a round.

## 9. Recommendation

**Adopt the committed `solver-merged/main.cpp` (A2 + V4 + the rule portfolio).**
- It solves the independent tight set on every seed (48/48, from 45/48). It solves every fresh
  and ID-permuted run (288/288, from 283/288). It raises ultratight from 131/144 to 137/144.
- It removes the front-end time sink on dense DAGs (0.41 s → 0.05 s mean) and the two weaknesses
  the verification branch reported (`dense_closure`, `weak_modules`).
- On the adversarial suites it never needs the annealing phase to rescue feasibility.
- One paired run lost validity against the baseline: a seed-luck case, solved on 2/9 seeds by
  the baseline and 4/9 by final3. The release suite is unchanged (+0.13 ± 1.04 points), and the
  max wall time stays at 4.42 s.

The rejected experiments (B, C, the Balas–Simonetti DP, the elite pool, `FB_INCR`) should stay
out of production. Their code and numbers are kept in `main_experimental.cpp`,
`incr_rejected.patch` and sections 4–6 for anyone who picks up the remaining failures.
