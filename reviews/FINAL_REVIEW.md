# Final review: `solver-merged` and the surrounding codebase

**Scope:**
- Reviewed `solver-merged/main.cpp`, which is the submission candidate.
- Also reviewed the component solvers, the evaluator, the test scripts and the docs.
- Read the tester's report, `reviews/TEST_REPORT.md`, and its raw data.

**Branch:** `claude/pensive-fermi-fjej8d`, reviewed at `8ed864b`.

**Ground rules:**
- No solver code or `files/local_scorer.cpp` was modified.
- Every experiment ran on scratch copies in `/tmp/claude-0/s/497404932109/scratchpad/reviewer/`.

**Where numbers come from.** Each number is labelled with its source:
- **[TR]** is taken from `reviews/TEST_REPORT.md` (the tester).
- **[RV]** I measured myself for this review.
- **[RES]** is from `solver-merged/RESULTS.md` or `SOLVER_COMPARISON.md`.

**How the [RV] runs were made:**
- 3 solver processes ran in parallel on a shared 4-CPU container. Timing-sensitive results therefore carry some load noise.
- Validity always comes from the unmodified reference scorer.
- None of these numbers is a contest score.

---

## 1. Executive summary

**Verdict:** `solver-merged` is a sound submission candidate. Ship it after two small, low-risk fixes:
- the `slotDP` out-of-bounds read;
- a deadline inside the annealing constructors.

One parameter change is then the best-supported next improvement: cap the slot-DP failure streak in the cost repair. Re-benchmark before adopting it.

The five most important points:

1. **The solver is correct and robust where it was tested.**
   - **Oracle:** 0 invalid and 0 suboptimal results against the exhaustive oracle, over 1,472 runs with N ≤ 9 [TR].
   - **Release suite:** 200/200 valid, 9242.85 points, ahead of solver-path (9210.85; 110 wins, 12 losses) [TR].
   - **Crashes and limits:** no crashes, no structurally invalid output, and at most 4.425 s and 18 MiB [TR].
2. **On very tight budgets, the feasibility front end (namespace `fb`) wastes most of its time.** I instrumented it and found two causes [RV]:
   - *The repair is too slow at N = 500.* The slot DP runs up to 2N consecutive failing attempts per repair round (`main.cpp:645`). On N = 500 that one step takes about 90 % of repair time. The cost ILS then gets only **5–16 kicks in 3.8 s**.
   - *The beam contributes nothing.* It takes about 1.2–1.6 s per run and was never the first source of a feasible order in about 190 of my runs.

   Capping the failure streak at 64 lifted the 9 hardest cases from **4/27 to 10/27** valid runs. Dropping the beam as well gave **14/27**. On the 36-instance ultratight set, the cap alone gave **31 → 34/36** valid, with no regression [RV]. Details are in §3.1.
3. **The "costmin beats merged" comparison in the test report is strongly biased.**
   - **7 of costmin's 14 successes are byte-identical to the certificate order that defined B** [RV].
   - On `costhard`, `mixedhard` and `zeroout`, merged misses B by only **12,241, 1,406 and 1,232 cost units**, which is ≤ 2·10⁻⁷ relative. It misses by the same amount with every seed.

   These "ultratight" budgets are partly an artefact of how they were made. There is still a genuine gap on the `unlock` and `rand` families (§3.1).
4. **There is a latent timeout risk.**
   - The cause: the annealing constructors (`an::greedyConstruct`, `main.cpp:1097`) check the clock only *before* each call. They run an EDF feasibility check for each candidate.
   - On a "staircase-deadline" instance I built, they took **1.3–2.0 s**.
   - Where `fb` runs to its 3.8 s cutoff first, wall time reached **4.886 s** [RV], 0.11 s under the 5 s limit.

   Details are in §3.2.
5. **The benchmarks used to select the solver never exercise the budget front end.** On all 200 release instances, the first feasible order came from EDF, Smith-tie EDF, greedy or the exact path, within 0.038 s [RV]. The repair, beam and ILS code never runs there. Every selection signal for that code comes from the small, self-generated ultratight and trap sets.

---

## 2. What works well (with evidence)

**Correctness**
- **Hard-constraint handling is exact and verified.** Propagated windows, closure counts and the EDF oracle (`fb::buildStructure` and `fb::edfComplete`) match exhaustive enumeration:
  - 412,408 prefixes, 0 mismatches or bound violations [RES, TR];
  - 736 oracle instances × 2 paths, 0 invalid and 0 suboptimal [TR].
- **Defence in depth on output.** Every incumbent is re-verified by an evaluator written independently of the search code:
  - `fb::tryOrder` and `an::promote`.
  - The final `accept` lambda (`main.cpp:1583`) checks again with `fb::evaluate` before printing.
  - The tester found no structurally invalid output in more than 2,300 runs [TR].
- **Arithmetic is exact.** Quality, gain and risk are held as integer thousandths, and cost as `int64` cross-products. The log score is used only to compare candidates. Both samples reproduce exactly [TR].
- **The move-delta self-tests are good engineering.** `SB_MOVETEST` and `ANNEAL_SELFTEST` found 0 mismatches over more than 400k legal moves [RES].

**Results**
- **It leads every repository solver on every benchmark set:**
  - release: +0.16 points per test over solver-path [TR];
  - stress: 1539.69 against solver-anneal's 1515.98 [TR];
  - ultratight and trap: it inherits solver-budget's feasibility [RES].
- **It stays well inside the limits.** p95 wall time 4.41 s, maximum 4.425 s even with 8 busy loops on 4 CPUs, and RSS ≤ 18.2 MiB [TR].

**Engineering**
- **The pipeline is well structured.** It finds a feasible order first, then improves the score, and keeps the best verified order. Small instances (N ≤ 9) go to an exhaustive search with pruning, which is optimal on the oracle sets.
- **The annealing is calibrated from sampled worsening moves.** The temperature is the median sampled worsening divided by ln 2. It works on the exact log-score delta, with the hard budget as a per-move filter.
  - `an` already has arc moves (`OP_ARC`, `main.cpp:1295`), driven by top-10 successor lists that are filtered for legality (`buildNeighbours`, `main.cpp:1252`).

---

## 3. Problems, ranked by expected impact on contest points

### 3.1 Algorithmic: the feasibility search on near-minimum budgets (highest impact; frequency unknown)

**Mechanism.** `fb::run` (`main.cpp:908–934`) runs this loop until it finds a feasible order or reaches `TL − 0.6` = 3.8 s:

1. `costRepair` from `cheapest` (`main.cpp:922`). In practice `cheapest` is already a repair local optimum, so this pass is mostly redundant. It only re-rolls the random slot DP.
2. A beam with doubling width (8 → 4096), which gets 20 % of the remaining time (`main.cpp:923–928`).
3. A 0.15 s cost-ILS slice: kick the cheapest order, then `costRepair` it.

**Measurements** [RV], instrumented copy `reviewer/inst2.cpp`, default settings:

| Instance | Time split in `fb` | ILS kicks | Outcome |
|---|---|---|---|
| `rand_n200_s1_ut` | repair 0.42 s, beam 1.56 s, ILS 1.67 s | 37 | stuck 0.21 % over B |
| `mixedhard_n500_s1_ut` | repair 0.59 s, beam 1.26 s, ILS 1.03 s | 8 | 1,406 units over B |
| `rand_n500_s1_ut` | the first pre-loop `costRepair` alone ran until **t = 1.8–3.1 s** | 0–2 | 0.2–0.5 % over B |

**Inside `costRepair` at N = 500:**
- The random slot DP took **1.6 of 1.7 s** on `rand_n500` and 1.7 of 1.85 s on `mixedhard`.
- On `mixedhard` it ran **20,659 slot DPs and 0 of them succeeded**.
- The cause: each round tries up to 2N = 1000 consecutive failing 13-slot DPs, at 2¹³·13 steps each, before it gives up (`main.cpp:644–647`).
- This turns each ILS kick into roughly 0.1–0.4 s at N = 500, so the ILS is starved.

**The beam:**
- At small widths the pair bound prunes every child and the beam returns at once.
- At large widths it runs out its time slice.
- **"beam" was never the first source of a feasible order in any of my runs.** The tally of first sources: repair 116, edf 6, greedy 6, smith 3, anneal 1, none 84.
- The ineffective pair bound is the cause that `RESULTS.md` already gives.

**Ablation** [RV], 9 hardest instances × seeds 1–3. The 9 are the 6 agent1 instances that ever failed and the tester's 3. Every arm uses the same merged binary; only the `fb` loop differs:

| Arm | Valid out of 27 |
|---|---|
| merged as shipped | 4 |
| `fb` loop replaced by a costmin-style ILS (no beam, no redundant repair, noisy closure restart every 50 kicks) | 3 |
| shipped loop, slot-DP failure cap 64 | **10** |
| costmin-style loop and failure cap 64 | **14** |
| `solver-budget SB_MODE=costmin SB_TIME=3.8` (for reference) | 14 |

- The failure cap is the main lever: it raises ILS kicks 5–10× (for example 8 → 41–55 on `mixedhard`).
- Restructuring the loop helps only once the kicks are cheap.
- On all 36 agent1 ultratight instances (seed 1):
  - shipped: **31/36**, 470.60 points;
  - cap 64: **34/36**, 504.97 points;
  - costmin-style loop with cap 64: 33/36, 500.42 points.
  - No instance was lost.
  - On the 31 instances that were valid in both arms, the points difference was −0.19 in total (range −0.25 to +0.06), which is within seed noise.
- These are single-seed results on a loaded machine. Treat them as strong hints, not as settled numbers.

**Why the test report's costmin comparison overstates the gap.**
- `make_tight.py` sets B to the cost of costmin's own run with seed 999.
- costmin's start is deterministic: EDF, then repair, then closure. It therefore often lands back in the same basin.
- **7 of costmin's 14 valid outputs are byte-for-byte the certificate** [RV].
- Merged builds its starting point differently (greedy constructions with pruning). It converges, with every seed, to a neighbouring local optimum a hair above B:
  - `costhard_n200_s1`: +12,241;
  - `mixedhard_n500_s1`: +1,406;
  - `zeroout_n500_s1`: +1,232.

  These look like artefacts of B being defined to the unit by one heuristic's local optimum.
- **A genuine gap remains** where costmin found orders cheaper than the certificate, or got closer:
  - `unlock_n500`: below B in 2 of 3 seeds, where merged is stuck at +0.083 % in every seed;
  - `unlock_n200`: about +0.38 % against +0.58–0.79 %.
- The failure cap closes much of this gap (above).

**SA never rescues feasibility:**
- SA itself only runs from a feasible start.
- `an::costRepair` (`main.cpp:1355`) is a weaker first-improvement descent. After `fb` fails it gets about 0.4–0.6 s.
- In my runs it rescued 1 of 11 failures (`unlock_n100_s1_ut`, first feasible at 3.83 s), which left only about 0.57 s for SA.

**Contest impact:**
- Each miss scores 0 instead of about 3–20 points.
- All 200 release instances and all 48 stress instances with a planted-cost budget were feasible [TR]. The problem only appears when B is within about 0.5 % of the best known cost.
- How often the hidden tests are that tight is unknown. The statement promises "controlled families where cost matters", so it is plausible for a few tests.

### 3.2 Robustness: the annealing constructors have no internal deadline (low probability, severe outcome)

**The mechanism:**
- `an::run` calls three `greedyConstruct` variants, each guarded only by `elapsed() < TL` *before* the call (`main.cpp:1520–1522`).
- Inside, every candidate at every slot runs a full EDF completion check (`main.cpp:1149`). Unlike `fb`, there is no saturated-slot pre-filter, so the worst case is O(N²·(N+M)·log N).
- Construction time is not reserved: `fb` gets until `TL − 0.6` (`main.cpp:1579`).

**Test inputs [RV]** (in `reviewer/`):
- `stair.in`: N = 500, no edges, windows `[1,k]` for agent k, and Smith ratios reversed. Each slot is saturated and the best-ratio candidates all fail the EDF check.
- `stair2_ut.in`: windows `[1,k+2]`, with B certified by costmin.

**Measured [RV]:**

| Instance | Constructor time | Wall time |
|---|---|---|
| `stair.in` | 1.3–1.45 s (`sa_start − an_start`) | 4.41 s (`fb` finished in 0.02 s) |
| `stair2_ut.in` | 1.76–2.03 s | 4.41 s |
| `stair_inf.in` (`stair.in` with B one below the only legal order's cost, so `fb` runs to 3.8 s) | — | **4.886 s** |

- A slower judge machine, or N = 500 with more ready candidates, could cross 5 s.
- That needs `fb` to fail at the same time. In my construction a feasible order did not exist (score 0 anyway). Still, the combination "saturated windows + budget `fb` cannot meet" is not exotic.
- On release N = 500 instances the constructors take 0.10 s on average and at most 0.14 s [RV]. So the normal-case cost is small, but **on staircase-like inputs they also take 1.3–2.0 s away from SA**.

The other timing items are fine:
- the SA final descent overruns by up to 0.05 s (`main.cpp:1453`);
- `fb` checks its deadline per beam level and per DP call.

### 3.3 Correctness bug: `slotDP` reads one element past the end (UB; benign in practice)

`main.cpp:592`: `int t = __builtin_popcount(m), slot = slots[t];` runs for `m = F−1`, where `t == b`, so it reads `slots[b]`.
- ASan reports a heap-buffer-overflow [TR]. The value is never used.
- The same line is in `solver-budget/main.cpp:577`.
- Fix: `int t = __builtin_popcount(m); if (t >= b) continue; int slot = slots[t];`. The tester verified it: 0 sanitizer findings in 102 runs [TR].
- Expected points impact: none today; it removes a latent hazard.

### 3.4 Reproducibility: wall-clock non-determinism

Every phase is bounded by `steady_clock`, so the same seed gives different orders. Validity on ultratight instances changes from run to run [TR].
- **Normal tests:** about ±0.1–0.4 points per N = 500 instance [TR].
- **Tight tests:** coin flips.

This also makes the failures above hard to replay. Both `RESULTS.md` and the tester already flag it.

### 3.5 Score-search gaps (small)

- Merged is ≤ 0.19 below solver-anneal on some N = 100 stress instances [TR].
- It is ≤ 0.126 below the *planted* order on 6 of 200 release risk instances [TR].

Both are about the size of the seed spread. I did not profile these. I make no claim about their cause beyond what the tester measured.

### 3.6 Minor issues

**In `main.cpp`:**
- **Fallback order:** when no feasible order exists, the program prints `f.cheap` even if `an` found a cheaper structural order (`main.cpp:1610`). It scores 0 either way; this is cosmetic.
- **ILS restart policy:** the ILS always restarts from the global `cheapest` with 2–8 random kicks. There is no acceptance criterion and no diversification beyond that. This is part of why every seed converges to the same near-miss in §3.1.
- **Wasted rounds:** `costRepair`'s 50-round outer loop re-runs `windowDP` over all N/6 windows each round, even when the previous round found nothing. This is cheap; it matters less than the slot DP.

**In the test tooling:**
- **Inherited RSS:** `bench.py` reads `RUSAGE_CHILDREN` max RSS, which includes the scorer processes from earlier rows. The tester saw a similar artefact in its own runner [TR].
- **`-Wpedantic`:** warnings on `__int128` (`main.cpp:348`) [TR]. Cosmetic.

### 3.7 Code quality and maintainability

**Two parsers and two models in one file.**
- `fb` and `an` each parse the input, hold their own copies of every array and compute their own closure and windows.
  - `fb` windows are 0-based; `an` windows are 1-based.
  - The two namespaces use slightly different tightening loops: `fb` iterates to a fixpoint, `an` does one pass.
- Both evaluators being independent is a *feature* for verification. Duplicating the whole model is not: each fix must be made twice.
  - The `slotDP` bug already exists in both `solver-budget` and `solver-merged`.

**Copy-paste lineage.**
- `namespace fb` is about 900 lines copied from `solver-budget/main.cpp`, and `namespace an` about 650 lines copied from `solver-anneal/main.cpp`. Fixes do not flow back.
- There are six solver directories with overlapping code. Only `solver-merged` matters for submission.

**Environment-variable sprawl.**
- There are 12 environment variables: `MERGED_*`, `SB_*` and `ANNEAL_*`, including the aliases `SB_TIME` and `SB_LOG`.
- All are read with `getenv` in the contest binary. That is harmless on the judge, but it hides which knobs are live.
- Note that `SB_MODE` (costmin, beam and so on) does *not* exist in merged, although some `SB_*` names do.

**Dead or near-dead code.**
- In merged, `beamSearch` never produced a first feasible order in my runs.
- `ANNEAL_MODE=pd` and `MERGED_NOFB` exist only for ablations.
- `fb`'s SA-related remnants were removed, which is good, but the selftest and movetest code ships in the contest binary. That is fine, but it adds about 150 lines.

**Global mutable state.**
- `fb::Qsum` is accumulated without a reset, and both namespaces keep static RNG state.
- `run()` therefore works only once per process. That is fine for the contest, but it prevents in-process testing or multi-start.

### 3.8 Test and benchmark gaps

1. **The release, development and holdout suites have loose budgets** from the front end's point of view. EDF alone is feasible on 141 of 200 release instances [RV], so these suites cannot detect regressions in the repair, beam or ILS code.
2. **The ultratight sets are self-referential.** Their budgets come from one heuristic (costmin, seed 999), which biases comparisons towards that heuristic (§3.1). There is no instance family whose tight budget comes from an *independent* source, such as the planted cost minus x %, checked feasible by a long run of a different solver.
3. **No adversarial timing family** (such as staircase windows) is in any suite. The tester's edge cases covered maximum sizes, not worst-case constructor paths.
4. **Single runs everywhere.** The documents compare sub-point gaps from one run per solver. The tester's 4-seed variance study is the exception.
5. **The sanitizer build is not part of `run_tests.sh quick`.**

---

## 4. Concrete improvements, prioritised

Each item gives what to change, where, the expected benefit, the risk and how to verify it.

### P0: before the next submission

**P0-1. Fix the `slotDP` out-of-bounds read**
- **Change:** `main.cpp:592` becomes `int t = __builtin_popcount(m); if (t >= b) continue; int slot = slots[t];`. Mirror it in `solver-budget/main.cpp:577`.
- **Benefit:** removes undefined behaviour.
- **Risk:** none. The full mask has no successors.
- **Verify:** the ASan command in TEST_REPORT F2, then `run_tests.sh quick`.

**P0-2. Give the annealing constructors a hard deadline and the saturated-slot filter**
- **Change:**
  - Pass a deadline into `an::greedyConstruct` (`main.cpp:1097`) and return `false` once it passes, checking every slot.
  - Prune candidates with `hi > d*` (port `fb::slackFilter`) before calling `edfComplete`, as `fb::greedyConstruct` already does.
  - Optionally skip the constructors entirely when `fb` failed and less than about 0.4 s remains.
- **Benefit:**
  - Removes the 4.886 s path (§3.2).
  - Returns up to about 1.8 s to SA on window-saturated instances.
- **Risk:** low. A constructor that is cut off just contributes no seed.
- **Verify:**
  - Wall time on `reviewer/stair_inf.in` drops to ≤ 4.45 s.
  - `sa_start − an_start` on `stair.in` falls well below 1.3 s.
  - The release total does not move beyond noise. Constructor time there is 0.10 s.

### P1: next, with an equal-time A/B on tight sets plus release

**P1-1. Cap the slot-DP failure streak in `fb::costRepair`**
- **Change:** at `main.cpp:645`, replace `fails < 2 * N` with a small cap such as `min(2*N, 64)`, or adapt it (for example halve it after a round without improvement).
- **Benefit:** 5–10× more ILS kicks at N = 500 [RV]:
  - hard 9: 4/27 → 10/27;
  - agent1 ultratight: 31 → 34/36;
  - no feasibility lost, and points on commonly-valid instances within noise.
- **Risk:**
  - Fewer slot DPs per repair could in principle weaken a single repair round. I saw no loss on 36 instances.
  - No effect on the release suite, which never enters `costRepair` [RV].
- **Verify:**
  - The 36 agent1 ultratight instances, the 12 tester ultratight instances and the trap instances, with ≥ 3 seeds each.
  - The release suite for regressions.

**P1-2. Restructure the `fb` loop after P1-1**
- **Change:**
  - Drop or shrink the beam to one small-width attempt.
  - Drop the redundant `costRepair(cheapest)` at the top of each iteration.
  - Run the ILS continuously with noisy `closureGreedy` restarts, as in `solver-budget`'s costmin mode (`solver-budget/main.cpp:983–995`).
- **Benefit:** with the cap this gave 14/27 against 10/27 on the hard 9 [RV]. It also simplifies the code.
- **Risk:** the beam might matter on families I did not test. `solver-budget/RESULTS.md` reports beam-only solving 18/36, but those are a subset of what repair solves.
- **Verify:** the same A/B as P1-1, plus `SB_NOIMPROVE` time-to-first-feasible on the tight N = 10–20 set from `run_tests.sh`.

**P1-3. Add a feasibility-first fallback, giving `an` more than leftovers**
- **Change:** when `fb` fails, keep handing `an::costRepair` the `fb` cheapest order. Better: let `fb`'s capped ILS keep running until about TL − 0.3, and give `an` only what is left after a fast constructor pass. `an`'s repair rescued 1 of 11 [RV], and `fb`'s ILS with the cap is the stronger tool.
- **Benefit:** a few more rescues on tight cases.
- **Risk:** less time for `an` when `fb` fails. That only costs points when SA would have had a feasible start, which it does not in that case.
- **Verify:** the same tight sets.

**P1-4. Deterministic work budgets**
- **Change:**
  - Bound `fb` phases by work counters: slot-DP calls, ILS kicks and SA iterations, calibrated to about 3.8 s and 0.6 s on the reference machine.
  - Keep the wall clock only as a safety net, for example stop at min(work budget, 4.3 s).
  - Expose a `MERGED_DETERMINISTIC=1` mode for testing first.
- **Benefit:** failures become replayable. On tight tests the outcome stops depending on machine load.
- **Risk:** on a slower judge, a work budget could overrun unless the safety net is kept. Make sure it is.
- **Verify:** the same seed gives the same output across 5 runs, including under load; the release total is unchanged within noise.

### P2: score search and structure (only after P0/P1; gains are small and unproven)

**P2-1. Sidney or chain term in the cost bound**
- **What:** this is next step 1 in `RESULTS.md`, intended to make the beam prune on `unlock`-like structure.
- **Assessment:** it only pays off if the beam is kept. Given P1-2, measure first whether a stronger bound turns the beam into a source of feasible orders at all. **I would not prioritise it over P1-1 and P1-2.**

**P2-2. Or-opt with reversal and predecessor neighbour lists in `an`**
- **What:** `an` already has successor-list arc moves. `solver-path` uses both incoming and outgoing candidate lists (12 neighbours) for block moves.
- **Assessment:** the measured gaps are ≤ 0.2 points on some instances and 0.13 against the planted order on risk N = 500 [TR]. This is worth one A/B on the release risk and gain families with 3+ seeds. Expected benefit: tenths of a point on a few tests.

**P2-3. A shared core for the duplicated model**
- **Change:** share one parsed instance between `fb` and `an`, still in one file, but keep the two independent *evaluators*.
- **Benefit:** fixes apply once.
- **Risk:** a refactor of the contest binary. Do it only with the full test suite and a byte-identical-output check at a fixed work budget (which needs P1-4).

**P2-4. Ultratight budgets from an independent source**
- **Change:** add ultratight instances whose B comes from a different solver, or from the planted cost minus x % certified by a long run of another solver.
- **Benefit:** removes the selection bias in §3.1.

---

## 5. Codebase-level review

### Repository organisation

The history reads clearly: specification → three agent solvers → coordinator comparison → path and exact solvers plus evaluator → merged → test report. Every directory has a `RESULTS.md`.

The drawback is that there are 6 solver directories, and only `solver-merged/` is the candidate. Consider these steps:
- Mark the others as archived in the top-level README.
- Move the shared generators (`solver-anneal/gen.py`, `solver-budget/make_tight.py`, `reviews/tests/gen_*.py`) and the oracle into one `tools/` folder. At the moment `run_tests.sh` reaches into three sibling directories.
- The `comparison/` folder and `solver-comparison-ultratight.csv` sit at the root. This is fine, but group them.

### Docs accuracy

- **`SOLVER_README.md`:**
  - Line 150 still says "No end-to-end solver has been measured yet". This is stale.
  - Its §0 and §3 are otherwise consistent with the code: 4.4 s cutoff, EDF and windows, exact log delta.
- **`solver-merged/RESULTS.md`:**
  - It is accurate on timing: front end until TL − 0.6, then annealing.
  - Its "Known failure" section lists 4 instances; the tester's runs show the set changes from run to run [TR].
  - Its diagnosis ("the pair bound cannot see chains, so the beam gets little pruning") is only part of the story. The larger cause is the slot-DP failure streak starving the ILS (§3.1).
- **`SOLVER_COMPARISON.md`:** it correctly caveats single runs. Its conclusion, "keep `solver-merged`", is supported.
- **`README.md` §4:** the "slack = 1" rule is correctly flagged as wrong by `SOLVER_README.md` §2.3. The code uses the corrected filter.

### Evaluator

`evaluator/benchmark.py` is a solid piece of work:
- a pinned scorer, identified by its blob hash;
- frozen seeds with a manifest hash;
- a native RSS launcher;
- a self-test.

Two gaps:
- Its families all have budgets that EDF or greedy meets immediately (§3.8). Add a tight-budget family, or the release suite cannot guard the code that matters for feasibility.
- Its p95 and max timing assume an idle machine; document the load conditions.

### Reproducibility

- Build commands are documented and consistent (`-O2 -std=c++17`).
- The judge's compiler flags are not known. solver-path's README recommends `-O3`.
- Wall-clock dependence (§3.4) is the main barrier to reproduction.
- The N = 500 tester ultratight instances are not committed, because of their size, and cannot be regenerated bit-for-bit [TR]. Commit a generator seed plus certificate instead, or compress them.

---

## 6. Suggested roadmap

1. **Now (under 1 hour of work):**
   - P0-1: the `slotDP` fix, in both copies.
   - P0-2: a constructor deadline plus the slack pre-filter.
   - Re-run `run_tests.sh quick`, the ASan pass, the staircase timing and the release suite. Submit.
2. **Next (half a day):**
   - P1-1: the slot-DP failure cap.
   - A/B on the 36 + 12 ultratight instances, the trap instances and release, with 3 seeds each and 1–2 processes per 4 CPUs.
   - If it holds, also try P1-2 (drop the beam, continuous ILS with closure restarts) and P1-3.
   - Update `RESULTS.md`'s failure diagnosis.
3. **Then:**
   - P1-4: deterministic work budgets, which makes every later A/B cheaper and replayable.
   - Add a tight-budget family and a staircase timing family to the evaluator (§3.8).
4. **Only if time remains:**
   - P2-2: neighbour or Or-opt moves for the risk and gain families.
   - P2-1: a Sidney bound, if the beam survives step 2.
   - P2-3: a shared model refactor.

---

### Appendix: [RV] artefacts (scratch, not committed)

All files are in `/tmp/claude-0/s/497404932109/scratchpad/reviewer/`:

| Files | Contents |
|---|---|
| `inst.cpp`, `inst2.cpp` | Instrumented copies of `solver-merged/main.cpp`, with time split, ILS counts and slot-DP counters. `INST_MODE=2` runs the costmin-style loop and `SLOTFAIL=n` sets the failure cap. Logic is otherwise unchanged. |
| `ab_results.txt`, `ab2.txt`, `ab3.txt` | A/B results (hard 9 × 3 seeds; agent1 36 × 1 seed). |
| `out*/` | Per-run outputs and logs. |
| `run_cm.sh`, `out/*_cm_*` | The costmin runs. |
| `cost.py` | Exact cost of an order, used for the over-budget margins. |
| `stair.in`, `stair_inf.in`, `stair2_ut.in` | The timing stress instances. |
| `release/` | The exported release suite, used for the first-feasible-source tally. |
