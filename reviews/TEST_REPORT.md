# Test report: `solver-merged/main.cpp`

**Target:** `solver-merged/main.cpp` at commit `e54d078` (branch `claude/pensive-fermi-fjej8d`), built with `g++ -O2 -std=c++17 -Wall -Wextra`, default cutoff of 4.4 s.

**Method:**
- Every validity and points judgement comes from the unmodified `files/local_scorer.cpp`, compiled into a scratch directory.
- Timing-sensitive runs were made one solver process at a time on a shared 4-CPU container. Exceptions are noted where they apply.
- No repository file was modified. The only additions are `reviews/`.
- Every instance is synthetic, from the repository's generators or from the tester's own generators. **None of the numbers below is a contest score.**

## 1. Summary

| # | Area | Verdict | Key numbers |
|---|---|---|---|
| 1a | Build warnings | **Pass** (cosmetic note) | `-Wall -Wextra`: 0 warnings. `-Wpedantic` adds 2 warnings: `__int128` is a GNU extension (line 348). |
| 1b | ASan/UBSan | **Fail (minor)** | 549 sanitizer runs. 4 aborted with the same **heap-buffer-overflow** (a 4-byte read 1 past the end) in `fb::slotDP`, line 592. After a one-line fix in a scratch copy, 102 more runs had 0 findings (UBSan: 0 findings in either pass). |
| 2a | README samples | Pass | 14.0714859355 (cost 113) and 0.1836316438 (cost 301), about 3 ms each, including 7 whitespace variants of each. |
| 2b | Existing suites | Pass | `run_tests.sh quick`: FAILURES 0, with 412,408 prefixes in the exhaustive self-test, 80/80 optimal on both paths, 60/60 tight cases feasible and 0 move-delta mismatches. `benchmark.py self-test`: all 10 checks verified. `smoke`: 6/6 valid, 106.2434 points. |
| 2c | Small N against the exhaustive oracle | Pass | **736 instances, 1,472 runs, 0 invalid, 0 suboptimal.** N = 2–9, 23 generator families, with the planted budget and with B set to the exact minimum cost. Run on the default exact path and on the heuristic path (`SB_NOEXACT=1 MERGED_TL=0.8`). Also +84 zero-quality sparse-gain runs (0 gaps) and 53 cross-checks against the evaluator's Python oracle (0 differences). |
| 3 | Edge cases and input robustness | Pass | 48 runs: 18 edge instances, 28 whitespace variants and 2 samples. All valid, `rc=0`, and the output format is exactly N tokens with single spaces and one trailing newline. |
| 4 | Time and memory | Pass | Default cutoff, 421 tester runs plus 234 evaluator runs: **max wall 4.425 s**, p95 4.414 s. **Peak RSS 18.2 MiB** (launcher measurement) and 16.0 MiB in the evaluator. Parsing the maximum input plus the minimal constructions takes ≤ 0.075 s. With 8 busy loops on 4 CPUs the max was still 4.425 s. |
| 5a | Evaluator suites | Pass | Release: **200/200 valid, 9242.854** (solver-path 200/200, 9210.849; EDF 173/200, 6965.846). Development: 16/16, 740.563. Holdout: 12/12, 541.394. |
| 5b | Ultratight (36, from `agent1/ut`) | **Known failure, reproduced** | Valid per run: **31, 32, 33 and 31** of 36. 30 are always valid, 35 valid in at least one run, and `unlockhard_n200_s2_ut` never. |
| 5c | Trap / trap2 (12) | Pass | merged 36/36 over 3 runs plus 12/12 with `MERGED_SEED=7`. solver-path 2/12; solver-budget and solver-anneal 12/12. |
| 6 | Determinism and variance | **Note** | Output is wall-clock dependent: the same seed gives different orders. Points spread up to 0.38 per instance on mixed N=500. Validity on ultratight cases flips between runs. |
| 7 | Adversarial and new families | **Fail on the tightest budgets only** | Stress set (48 instances, B = planted cost): 48/48 valid, best total of all solvers. Tester ultratight set (12): **9, 10 and 10 valid** in 3 runs. `rand_n200_s1_ut` failed every time, 0.49 % over budget, and still failed with a 20 s cutoff. No crash, no timeout and no structurally invalid order were found. |

## 2. Failures and anomalies, with reproduction

Paths below are relative to the repository root. `$BIN` is a scratch build directory; `T` is my scratch directory, `/tmp/claude-0/s/497404932109/scratchpad/tester`.

### F1. Infeasible output on ultratight budgets (0 points), varying between runs

This reproduces the known failure in `solver-merged/RESULTS.md`, with more runs and new instances.

**Agent1 ultratight set:** 4 full runs, which were the default seed twice, `MERGED_SEED=1` and `MERGED_SEED=2`. A failing run prints the cheapest structural order, which the scorer rejects with "token-cost budget exceeded". The pattern is V = valid, - = over budget, in run order r0, r1, s1, s2:

| Instance | Pattern |
|---|---|
| `costhard_n200_s1_ut` | `--V-` |
| `mixedhard_n500_s1_ut` | `-V--` |
| `unlock_n200_s1_ut` | `VV--` |
| `unlock_n500_s1_ut` | `--V-` |
| `unlockhard_n200_s2_ut` | `----` |
| `unlockhard_n500_s1_ut` | `--VV` |

**Tester ultratight set:**
- How it was made: my families were passed through `solver-budget/make_tight.py --time 10`, so B is the cost of the cheapest order that a 10 s cost-only run of solver-budget found.
- Results across runs r0, s5 and r2:
  - `rand_n200_s1_ut`: `---`
  - `rand_n500_s1_ut`: `-V-`
  - `zeroout_n500_s1_ut`: `--V`
- `rand_n200_s1_ut` is committed as `reviews/tests/feasfail_rand_n200_s1_ut.in`. Merged's cost against B:

| Cutoff | Over budget by |
|---|---|
| 4.4 s | 0.486 % |
| 10 s | 0.431 % |
| 20 s | 0.232 % |

```bash
g++ -O2 -std=c++17 -Wall -Wextra solver-merged/main.cpp -o $BIN/merged
g++ -O2 -std=c++17 files/local_scorer.cpp -o $BIN/scorer
MERGED_LOG=1 $BIN/merged < reviews/tests/feasfail_rand_n200_s1_ut.in > o.txt   # stderr: FEASIBILITY FAILURE
$BIN/scorer reviews/tests/feasfail_rand_n200_s1_ut.in o.txt                    # valid: no (budget exceeded)
```

**Evidence that the front end spends its time poorly on these cases:**
- The setup: 9 hard instances (the 6 ever-failing agent1 cases and the 3 tester cases above), run through solver-budget's own cost-only ILS. The command was `SB_MODE=costmin SB_TIME=3.8 SB_SEED={1,2,3} solver-budget`, which is the same code family and less time than merged's front end gets.
- **Results:**
  - costmin: **14/27 orders that the scorer accepted** (`reviews/tests/results/costmin_probe.txt`).
  - merged at the default cutoff: **9/33 valid** across all its runs on the same instances.
  - On `rand_n200_s1_ut`, costmin reached 0.02 % over budget in 4.4 s (seed 2) and exactly B with seed 1. Merged was still 0.23 % over after 20 s.
- **Caveat (selection bias):** these budgets *were defined* by costmin runs (seed 999, 10 s), so costmin is favoured on them. Even so, the result points at time allocation: the front end's beam-width doubling and 0.15 s ILS slices, against a plain cost ILS with noisy closure-greedy restarts.
- **Untested:** whether a costmin-style ILS slice would cost points elsewhere.
- How often real tests are this tight is unknown.

### F2. Sanitizer: heap-buffer-overflow in `fb::slotDP` (UB; benign in practice)

At `solver-merged/main.cpp:592`, `int t = __builtin_popcount(m), slot = slots[t];` runs for the full mask `m = F-1`, where `t == b` and `slots[b]` is one past the end. The value is never used, because every `x` is skipped for the full mask. Under glibc the read stays inside the malloc chunk: a 52-byte request has 56 usable bytes. So the `-O2` build was never observed to misbehave, but this is undefined behaviour.

- **Fix, tried only in a scratch copy:** `int t = __builtin_popcount(m); if (t >= b) continue; int slot = slots[t];`
- **Trigger:** any run that reaches `randomSlotDP`, which is the cost repair with the first construction over budget.

```bash
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=c++17 solver-merged/main.cpp -o $BIN/merged_san
MERGED_TL=1.5 $BIN/merged_san < reviews/tests/asan_slotdp_unlock_n100_s2_ut.in > /dev/null
# ==ERROR: AddressSanitizer: heap-buffer-overflow ... READ of size 4
#   #0 slotDP main.cpp:592  #1 randomSlotDP main.cpp:634  #2 costRepair main.cpp:646  #3 fb::run main.cpp:915  #4 main main.cpp:1579
```

- **Sanitizer pass 1:** 549 runs over samples, edge cases, whitespace variants, a third of the oracle instances on both paths, the N=500 stress instances and 2 ultratight instances. Exactly 4 aborts, all at this site. The logs are in `reviews/tests/results/sanitizer_run1.log`.
- **Pass 2 (patched scratch copy):** 102 runs over every stress, ultratight and edge instance with `MERGED_TL=1.5`. **0 ASan, UBSan or LSan findings.** The 7 invalid outputs in that pass were ultratight budget misses by the roughly 3× slower sanitizer build, not memory errors.

### F3. Same input, same seed, different output (non-determinism)

Cutoffs use wall-clock time, so results depend on machine speed and load:
- On trap instances, 3 runs with the default seed gave different points, for example 12.391, 12.415 and 12.401 on `trap_500_3`.
- On ultratight instances, validity itself flipped between two default-seed runs (r0 against r1).

Failures cannot be replayed exactly. `RESULTS.md` already lists "Make the feasibility search deterministic" as a next step.

### F4. Small score gaps (well under 1 point)

- **Against solver-anneal, on the tester stress set at the default cutoff:** merged was below the best repository solver by more than 0.05 on 11 of 48 instances. The largest gap was 0.19 (`riskgain_n100_s1`: 76.98 against solver-anneal's 77.15). The deficits were mostly at N=100, in the rand, riskgain, skew and zeroout families.
- **Against the planted order, on release:** merged scored below the generator's planted order on 6 of 200 release instances, all in the risk family (N=160: 2; N=500: 4). The largest deficit was 0.126 (`risk-n500-s323035`). The planted order is never available to a solver, but this shows the annealing does not fully recover a planted low-risk Hamiltonian path at N=500.
- **Against solver-budget, on sparse-gain (Q = 0, about N gain arcs):** merged was slightly below solver-budget on 2 of 4 instances, by 0.04–0.11.
- **Context:** these gaps are about the size of merged's own seed spread (F3 and §3.3). Merged's totals were still the best.

### F5. `-Wpedantic` (cosmetic)

There are 2 warnings, "ISO C++ does not support `__int128`" at line 348. They are harmless with g++.

**Not found:**
- No crash (`rc ≠ 0`) in any of more than 2,300 non-sanitizer solver runs.
- No timeout.
- No output that broke the permutation, window or precedence rules.
- No extra stdout output.
- Every invalid verdict was a budget overrun on an ultratight instance, and the solver also reports these on stderr.

## 3. Measurements

### 3.1 Evaluator suites (default cutoff)

Command: `cd evaluator && python3 benchmark.py run --suite <s> --solver merged=$BIN/merged [--solver path=$BIN/path --edf] --json ...`

| Suite | Merged valid | Merged points | Max wall | p95 wall | Peak RSS | Comparison |
|---|---|---|---|---|---|---|
| smoke (6) | 6 (1 valid zero) | 106.2434 | 4.409 s | 4.409 s | 15.3 MiB | |
| development (16) | 16 | 740.5634 | 4.411 s | 4.411 s | 15.8 MiB | |
| holdout (12) | 12 | 541.3939 | 4.410 s | 4.410 s | 15.8 MiB | |
| **release (200)** | **200** | **9242.8538** | 4.413 s | 4.410 s | 16.0 MiB | solver-path 200 valid, 9210.8493, max 4.416 s. EDF 173 valid, 6965.8460. |

**Release by family, merged against solver-path:**

| Family | merged | path |
|---|---|---|
| cost | 864.54 | 862.65 |
| gain | 4163.77 | 4157.85 |
| risk | 2554.39 | 2547.48 |
| mixed | 1660.15 | 1642.88 |

**Merged − path:**
- Total +32.00: 110 wins, 12 losses and 78 ties; median +0.025.
- Per test by N: N=8 0.000; N=30 +0.037; N=80 +0.040; N=160 +0.168; N=500 +0.555.
- Worst losses were −0.20 (`gain-n80-s322018`), −0.19 and −0.16.

**Caveat:** part of the release run overlapped with my single-threaded oracle and sanitizer jobs, so at most 2 extra processes ran on 4 CPUs. Both solvers were interleaved per instance, so the effect is shared.

The per-instance rows are in `reviews/tests/results/release_per_instance.csv`, plus `*_per_instance.csv` for the other suites.

### 3.2 Timing and memory (merged, default cutoff)

| Measurement | Value |
|---|---|
| Tester runs measured with `evaluator/measure.cpp` (237 runs) | max **4.425 s**, p95 4.410 s; peak RSS max **18.2 MiB** |
| All tester default-cutoff runs (421) | max 4.425 s, p95 4.414 s |
| 5 maximum-size inputs × 5 runs: `maxcost_n500_B1e15`, `free_n500_B1e15`, `dense_m5000_n500` (3-decimal matrices), release mixed and cost N=500 | wall 4.404–4.425 s; RSS 15.6–16.2 MiB |
| Same 5 inputs with `MERGED_TL=0` (parse + minimal constructions, whole process) | 0.036–0.075 s |
| 4 busy loops on 4 CPUs (8 instances) | max 4.422 s, all valid |
| 8 busy loops on 4 CPUs (8 instances) | max 4.425 s, all valid |

- The margin to the 5 s limit is about 0.575 s of wall clock.
- The RSS readings in `edge.csv`, `trap_*.csv`, `ut_r0.csv` and `ut_s1.csv` come from an earlier version of my runner. That version inherited the Python parent's RSS (about 48 MiB), so ignore those RSS columns. Timing and validity in those files are unaffected.

### 3.3 Variance (13 N=500 release instances × 4 seeds: default, 1, 2, 3)

- All 52 runs were valid.
- Totals were 349.55, 349.36, 349.79 and 349.44.
- Per-instance spread (max − min):
  - cost: 0.002–0.004
  - mixed: 0.08–0.38
- Ultratight (36 × 4 runs): valid counts 31, 32, 33 and 31; points 472.77, 487.91, 478.73 and 470.49. On always-valid instances the points spread was at most 0.10.

### 3.4 Stress families from the tester generator (48 instances; N = 100/200/500 × seeds 1–2; B = planted cost)

Generator: `python3 reviews/tests/gen_stress.py FAMILY N SEED`. Each cell is valid / total points.

| Family | merged | path | budget | anneal | EDF | planted |
|---|---|---|---|---|---|---|
| deepunlock | 6 / 84.67 | 2 / 31.05 | 6 / 84.67 | 4 / 62.05 | 0 / 0 | 6 / 79.24 |
| entangled | 6 / 83.26 | 6 / 83.13 | 6 / 83.26 | 6 / 83.26 | 2 / 29.76 | 6 / 81.03 |
| rand | 6 / 232.20 | 6 / 214.46 | 6 / 227.14 | 6 / 231.86 | 0 / 0 | 6 / 78.21 |
| riskgain | 6 / 354.28 | 6 / 352.10 | 6 / 353.96 | 6 / **354.55** | 6 / 275.10 | 6 / 271.92 |
| sidney | 6 / 78.74 | 0 / 0 | 6 / 78.74 | 6 / 78.74 | 0 / 0 | 6 / 78.74 |
| skew | 6 / 172.23 | 6 / 164.10 | 6 / 168.41 | 6 / 171.77 | 0 / 0 | 6 / 78.72 |
| ties | 6 / 362.28 | 6 / 361.68 | 6 / 362.28 | 6 / 362.28 | 6 / 299.49 | 6 / 298.73 |
| zeroout | 6 / 172.03 | 6 / 163.72 | 6 / 168.67 | 6 / 171.47 | 0 / 0 | 6 / 79.14 |
| **Total** | **48 / 1539.69** | 38 / 1370.24 | 48 / 1527.12 | 46 / 1515.98 | 14 / 604.35 | 48 / 1045.73 |

- Merged was never below the planted order on these instances.
- Sparse-gain (Q = 0) at N=200/500, 4 instances: merged 65.65, budget 65.05, anneal 65.26, path 42.16. All valid.

### 3.5 Tester ultratight set (12 instances, `make_tight.py --time 10`)

| Solver | Valid / 12 | Points |
|---|---|---|
| merged (run 1) | 9 | 156.28 |
| merged (`MERGED_SEED=5`) | 10 | 170.97 |
| merged (run 2) | 10 | 177.02 |
| solver-budget | 9 | 155.00 |
| solver-anneal | 8 | 144.88 |
| solver-path | 4 | 76.57 |

- Notes on the budgets:
  - `rand` budgets were cut 37 % below the planted cost.
  - `zeroout_n500` was cut 1.29 %.
  - The other families stayed within 0.06 % of the planted cost.
- Merged failed only on `rand_n200`, `rand_n500` and `zeroout_n500`, and each of those was failed by every repository solver at least once.

### 3.6 Correctness details

**Oracle sweep:** `python3 reviews/tests/oracle_check.py --bin $BIN/merged --scorer $BIN/scorer --oracle $BIN/oracle --work DIR --per-fam 16`.

- **Generator families:**
  - Tester: rand, deepunlock, entangled, riskgain, zeroout, skew, ties and sidney.
  - solver-anneal: cost, collab, risk, mixed, trap and trap2.
  - solver-budget: cost, collab, risk, mixed and unlock.
  - evaluator: cost, gain, risk and mixed.
- **Instance count:** 368 base instances plus 368 copies with B set to the exact minimum cost.
- **Result:** 0 invalid and a gap of 0.0 on every run, on both paths.

**Edge instances** (`python3 reviews/tests/gen_edge.py DIR`), all valid. Points shown where useful:
- N=1 with Q=0: 36.788. N=1 with cost = B. N=1 at maximum size.
- N=2 forced by precedence. N=2 forced by budget: 0.0, which is optimal.
- Every window fixed with cost = B, N=500: 14.891.
- M=0 with every window [1,N] and B = 10^15.
- M=5000 near-chain, with B = 10^15 and with B = planted cost.
- Zero outputs everywhere, with cost = B.
- Identical agents with cost = B. Equal Smith ratios.
- Maximum-cost instance: all maxima, N=500, B = the exact cost of 6.3625·10^13, giving 13.561. The same instance with B = 10^15 and padded reals such as `100.000`.
- Q + G = 0 at N=5 and N=500: 0.0, valid.
- S = R = 0.
- Number formats `100`, `0.5`, `7.125`, `100.000`, `000`, `007.1`, `000.001`.

**Whitespace variants** (`python3 reviews/tests/gen_ws.py SRC PREFIX`): tabs, multiple spaces, CRLF, a single line, trailing whitespace with no final newline, leading blank lines, and random mixed separators. These were applied to both samples, `formats_n60` and `fixed_n500`. All valid, and the samples gave identical points.

## 4. Problems ranked by expected impact on contest points

1. **Budget feasibility on near-minimum budgets (F1).**
   - Impact: each miss scores 0 instead of roughly 10–15 points.
   - Measured misses: 3–5 of 36 agent1 ultratight runs, 2–3 of 12 tester ultratight runs, and 0 elsewhere.
   - On the 9 hardest cases a plain cost-only ILS got feasible orders far more often (14/27 against 9/33), with the selection-bias caveat.
   - Real impact depends on how many judge tests have budgets this close to the minimum, which is unknown. Every evaluator and stress instance with a planted-cost budget was 100 % valid.
   - Suggested next experiment: give part of the front-end window to a costmin-style ILS with noisy closure restarts, then re-run release and both ultratight sets.
2. **Wall-clock non-determinism (F3).**
   - It turns borderline-feasible tests into coin flips and makes failures hard to reproduce.
   - On normal instances the effect is ±0.1–0.4 points per test.
3. **Score-search gaps (F4).**
   - At most about 0.2 points per instance against solver-anneal or solver-budget on some tester families, and 0.13 below the planted order on some risk N=500 instances.
   - Totals still lead every repository solver: release +0.16 per test over solver-path, and stress +0.49 per test over solver-anneal.
4. **ASan heap-buffer-overflow in `slotDP` (F2).**
   - Undefined behaviour, never observed to affect output in the `-O2` build. It is a one-line fix.
   - It is worth fixing because a different allocator or compiler could in principle behave differently.
5. **Timing margin.**
   - Measured maximum of 4.425 s, also under 2× CPU oversubscription, against a 5 s limit.
   - This is fine unless the judge counts process start-up very differently.
6. **`-Wpedantic` `__int128` warnings (F5).** Cosmetic.

## 5. Files

**Under `reviews/tests/`:**
- Generators: `gen_stress.py`, `gen_edge.py` and `gen_ws.py`.
- Runners: `run_set.py`, which records wall time, RSS via `evaluator/measure.cpp`, a strict format check and the scorer verdict, and `oracle_check.py`.
- Failing instances:
  - `asan_slotdp_unlock_n100_s2_ut.in` (copy of `agent1/ut/unlock_n100_s2_ut.in`)
  - `feasfail_rand_n200_s1_ut.in`
- `results/`: raw CSVs and logs for every table above.

**Not committed (scratch only):**
- The N=500 tester ultratight instances `rand_n500_s1_ut` and `zeroout_n500_s1_ut`, about 2 MB each. They are in `/tmp/claude-0/s/497404932109/scratchpad/tester/myut/`.
- Note that their budgets come from a time-limited `make_tight.py` run, so they cannot be regenerated bit-for-bit.
