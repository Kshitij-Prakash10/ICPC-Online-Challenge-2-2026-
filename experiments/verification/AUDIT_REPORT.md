# Independent Verification, Adversarial Audit & Integration Report

**Target Repository:** `https://github.com/Kshitij-Prakash10/ICPC-Online-Challenge-2-2026-`  
**Baseline Commit:** `c34e471ca863633ec0ee42c1e58a37d6cd19bb7f`  
**Verification Branch:** `optimization/verification-and-integration`  
**Audit Date:** 2026-12-20  
**Environment:** Ubuntu 24.04 Linux x86_64, 2 vCPU Intel Xeon @ 2.30 GHz, 7.8 GiB RAM, `g++ 13.3.0` (`-O2 -std=c++17 -Wall -Wextra`), Python 3.12.16.  
**Ground Truth:** Unmodified `files/local_scorer.cpp` (SHA-256 verified in every benchmark manifest).

> **Status after merge into `main` (2026-12-21).** This report audits `c34e471`. The advanced-feasibility branch (`experiments/advanced-feasibility/REPORT.md`) and the advanced-score branch (`experiments/advanced-score/`) were merged afterwards, so §1's statement that neither branch existed was true only at audit time. Weakness 5.2 is resolved: `weak_modules` is now solved by `fb`'s closure construction on every adversarial run (no anneal rescue), and `stress_deepunlock_n500_s7` is valid on all three seeds (independent tight set 48/48). The cost of weakness 5.1 is gone because the exact-Sidney constructor is fast (`fb` time on `dense_closure_n500` about 1.3 s → 0.06 s), although the call at the cited line still receives the full cutoff. Weaknesses 5.3–5.5 are still open.

---

## 1. Executive Summary & Final Submission Recommendation

- **Verdict:** **`solver-merged/main.cpp` (with the minimal verified diagnostic fix applied on this branch) remains the strongest and most reliable submission candidate** among all available implementations in the repository.
- **No external Agent 1 (advanced feasibility) or Agent 2 (advanced score) branches/candidates were present on the repository at audit time.** All baseline verification, adversarial stress testing, exact-oracle checking, historical recalculation, and multi-solver candidate ranking have been completed independently, and a single-command evaluator (`experiments/verification/evaluate_candidates.py`) is ready to benchmark future candidates and any integrated build on identical suites.
- **Key Verified Findings:**
  1. **Confirmed Diagnostic Bug Fixed & Verified (§2):** Under `MERGED_NOFB=1`, skipping `fb::run()` left `fb::N`, `fb::Bud`, `fb::Qsum`, and `fb`'s constraint arrays uninitialized, causing the final `accept()` check to reject valid annealing outputs (`FEASIBILITY FAILURE`, `feasible=0`, `points=-1`) while still emitting the valid permutation on `stdout`. Separated `fb::loadInstance()` from `fb::run()`, standardized boolean environment-flag parsing (`envFlag()` so `=0` disables flags consistently), and added `N=1` log consistency. Passed **342/342** flag-combination regression checks with **0** regressions and **byte-for-byte identical** default-mode deterministic output vs baseline `c34e471`.
  2. **Correctness & Memory Safety Strong (§3–§4):** Historical `fb::slotDP` OOB read is confirmed fixed on `reviews/tests/asan_slotdp_unlock_n100_s2_ut.in`. **0** ASan/UBSan/LSan findings across 40 adversarial sanitizer runs + C++ deep differential oracle (`4,638` prefixes, `480` exact `windowDP` checks, `480` exact `slotDP` checks, `59,018` exhaustive `fb`/`an` move-delta & legality checks — **0** errors). **80/80** exact optimal on small $N \le 9$ across all 20 adversarial families (both default and `SB_NOEXACT=1`), **60/60** valid on $N \in \{12,16,18\}$ at exact subset-DP minimum cost, and **68/68** metamorphic checks passed.
  3. **Newly Uncovered Weaknesses & Blind Spots in Current Main (§5):**
     - **`closureGreedy` time leak on dense DAGs after feasibility is already achieved:** Even when `greedy` finds a valid order in `0.040 s`, `fb::run` (`main.cpp:928–931`) still runs `closureGreedy` with full deadline `cutoff` (`4.05 s`) instead of `cutoff * 0.2`. On `adv_dense_closure_n500` ($M = 5000$), `closureGreedy` consumed **1.70 s** (`fb_end = 1.739 s`, `sa_start = 1.816 s`), starving SA of ~40% of its runtime.
     - **Shallow 1-hop `closureGreedy` extension & short `L <= 3..4` moves on deep/multi-level DAG modules:** On `adv_weak_modules` ($N = 100, 300$), `fb` failed to achieve feasibility within its front-end window and had to be rescued by `an`'s 24-step Sidney lookahead (`src=anneal`). On `stress_deepunlock_n500_s7`, all merged variants still fail `0/3`.
     - **Cross-machine miscalibration of `MERGED_DETERMINISTIC=1`:** On this 2.30 GHz VM, **9/9** idle $N=500$ runs under `MERGED_DETERMINISTIC=1` hit the `4.55 s` hard wall safety stop at only `56%–99%` of the 4.4 work-second budget, prematurely truncating SA cooling (e.g., `release_risk_n500`: `48.113` vs `48.934` in wall-clock mode, `−0.821` pts). Default wall-clock mode (`4.4 s`) MUST remain the contest default.
     - **Static `Hest` in `an::buildNeighbours`:** Never refreshed when `Q + G` grows from zero or changes substantially during SA.
  4. **Timing & Contention Margin Safe (§6):** Default `4.4 s` wall-clock mode had **0 timeouts** across all quiet and contended runs: quiet max **4.440 s** (`0.560 s` margin to 5 s), 2× CPU contention max **4.420 s**, 4× CPU contention max **4.471 s** (`0.529 s` margin), peak RSS **10.1 MiB** (vs 256 MiB limit), teardown overhead **≤ 0.021 s**.
  5. **Historical Claims Audited (§7):** Independently verified that `RESULTS.md:145`'s claim `"N = 30 (both families): 0 (the exact path decides)"` is **incorrect** (`exactSmall` runs only for `N <= 9`); confirmed `release` (200 cases) invokes **0/200** repair/closure/ILS runs (`max first_feasible_t = 0.0387 s`); documented the uncommitted `9242.56` baseline discrepancy vs `ab_review_fixes/release_new.json` (`9243.5621`); confirmed `det_all.txt` had `21/24` runs ≥ 4.55 s (not 22) with 1 validity loss under load (`unlock_n200_s1_ut`); and confirmed no historical ablation relied on `MERGED_NOFB`.

---

## 2. Confirmed Diagnostic Bug Investigation & Minimal Fix

### Root Cause
In baseline `c34e471` (`solver-merged/main.cpp:1693–1718`):
1. `if (!getenv("MERGED_NOFB")) f = fb::run(PROC_START, max(0.0, TL - 0.35));` skipped `fb::run()` entirely when `MERGED_NOFB=1`.
2. `fb::N`, `fb::L0`, `fb::Bud`, `fb::M`, `fb::Qsum`, and `fb`'s instance vectors (`Qt, O, W, PO, Sm, Rm, edges, lo0, hi0`) were initialized *only* inside `fb::run()`.
3. The final `accept()` lambda called `fb::evaluate(p)` and checked `a.C <= fb::Bud`. Because `fb::N == 0`, `fb::evaluate(p)` rejected every annealing result (`p.size() != 0`), keeping `bestPts = -1` and `feasible = false`.
4. `stderr` printed `MERGED: FEASIBILITY FAILURE` and `feasible=0 points=-1.0000000000`, while fallback line 1725 (`else if (!a.ord.empty()) out = &a.ord;`) still printed the valid permutation on `stdout` (scored `valid: yes`, `cost: 113 / 150`, `points: 14.0714859355` by `local_scorer`).
5. Additionally, boolean environment checks (`MERGED_NOFB`, `MERGED_LOG`, `SB_LOG`, `SB_NOEXACT`, `SB_NOIMPROVE`, `SB_SELFTEST`, `ANNEAL_SELFTEST`, `MERGED_WORKDUMP`) tested `getenv(...) != nullptr`, treating `"0"` as enabled (unlike `MERGED_DETERMINISTIC`), and `N == 1` exited before emitting `MERGED_LOG`.

### Minimal Fix Applied (`solver-merged/main.cpp`)
- Added 3-line `envFlag(const char* name)` helper treating unset, `""`, and `"0"` as disabled.
- Extracted `fb::loadInstance()` (populates only the immutable validation model from `g_inst` and resets `Qsum = 0`) and called it unconditionally in `main()` before the `MERGED_NOFB` check (`fb::run()` guards with `if (!instanceLoaded) loadInstance();` so default mode performs zero extra work and touches zero work counters or RNG state).
- Emitted consistent `MERGED_LOG` diagnostics on `n == 1` using `fb::evaluate({0})`.

### Verification Evidence (`experiments/verification/results/flags_diagnostics_regression.json`)
- Reproducer (`MERGED_NOFB=1 MERGED_LOG=1 MERGED_TL=0.1` on `sample1.in`):
  - Before fix: `FEASIBILITY FAILURE`, `feasible=0 points=-1.0000000000` (official scorer: `valid: yes, 14.0714859355`).
  - After fix: `MERGED n=4 exact=0 first_feasible_t=0.0009 src=anneal ... feasible=1 points=14.0714859355` (official scorer: `valid: yes, 14.0714859355`, no `FEASIBILITY FAILURE`).
- Regression suite (`test_flags_and_diagnostics.py` across `MERGED_NOFB`, `MERGED_LOG`, `SB_NOEXACT`, `SB_NOIMPROVE`, `MERGED_DETERMINISTIC`, `MERGED_SEED` on `sample1`, `sample2`, `edge_n1_q0`, `edge_n1_costeqB`, `edge_zero_qual`, `dev_mixed_n40`, `feasfail_rand_n200_s1_ut`):
  - **342 / 342** flag-combination checks passed (**0** failures).
  - **4 / 4** deterministic replay checks byte-identical.
  - **4 / 4** default-mode deterministic checks byte-identical to unpatched baseline `c34e471`.

---

## 3. Full Correctness & Sanitizer Audit

| Check | Tool / Artifact | Scope | Result |
|---|---|---|---|
| Compiler warnings | `g++ -O2 -std=c++17 -Wall -Wextra -Wshadow -Wformat=2 -Wnull-dereference` | `solver-merged/main.cpp` | **0 warnings** (`-Wpedantic` adds only 2 cosmetic `__int128` notes at line 423) |
| Historical `slotDP` OOB reproducer | ASan + UBSan on `reviews/tests/asan_slotdp_unlock_n100_s2_ut.in` | Fixed build, `MERGED_TL=1.5` | **0 sanitizer findings** (confirmed fixed) |
| Adversarial ASan/UBSan/LSan sweep | `results/sanitizer_sweep.json` | 40 runs across 20 adversarial families + `default`, `MERGED_NOFB=1`, `MERGED_DETERMINISTIC=1 ANNEAL_MODE=pd` | **0 sanitizer findings** |
| C++ Deep Differential Oracle (ASan/UBSan) | `deep_oracle_test.cpp` → `results/deep_oracle_san.log` | 114 feasible + 6 infeasible instances (4,638 prefixes) | `edf_fb_err=0`, `edf_an_err=0`, `bound_viol=0`, `leaf_err=0`, `slack_false_reject=0`, `slack_false_accept=0` |
| Exact DP optimality vs $b!$ brute force | `deep_oracle_test.cpp` → `results/deep_oracle_san.log` | 480 `windowDP` calls + 480 noncontiguous `slotDP` calls | **480/480** `windowDP` exact (`241` improved), **480/480** `slotDP` exact (`160` improved), `dpBad=0` |
| Exhaustive move legality & delta audit | `deep_oracle_test.cpp` → `results/deep_oracle_san.log` | 120 random instances (`N=4..12`) | **59,018** moves checked (`an_blk=19260`, `an_swp=2687`, `an_rev=14325`, `fb_blk=19260`, `fb_swp=3486`, `dlog=1465`): **0 errors** |
| Small-N exhaustive full-score oracle | `oracle_and_metamorphic.py` → `results/oracle_and_metamorphic.json` | 20 adversarial families × `N={7,9}` × `{planted B, proven min B}` | **80/80** optimal on default (`max_gap=0.0`); **80/80** optimal on `SB_NOEXACT=1` (`max_gap=0.0`) |
| Exact subset-DP tight budgets | `oracle_and_metamorphic.py` → `results/oracle_and_metamorphic.json` | 20 adversarial families × `N={12,16,18}` at `B = exact min cost` | **60/60** valid, `0` below proven minimum |
| Metamorphic tests (M1–M5) | `oracle_and_metamorphic.py` → `results/oracle_and_metamorphic.json` | 68 checks: M1 relabel (12), M2 transitive edges (12), M3 whitespace (24), M4 decimal format (12), M5 analytic fixed-cost shift $e^{-\Delta C/B}$ (8) | **68/68** passed |
| Evaluator self-test | `python3 evaluator/benchmark.py self-test` | 6 fixtures + 4 runner fault modes | **10/10** verified |

### Structural & Mathematical Audit Notes
- **Exactness of `fb::slackFilter`:** Both proved theoretically via Hall's condition on propagated convex intervals and confirmed empirically (`0` false rejects and `0` false accepts over `4,638` prefixes).
- **Exactness of `fb::slotDP` direct-edge bounds (`main.cpp:666–667`):** Audited carefully — using direct `predl`/`succ` for fixed neighbors plus transitive `pm` inside selected slots is exact because any directed path from a fixed ancestor $z$ to a selected node $x$ must cross a last fixed node $v_i \to v_{i+1}$ where $v_{i+1}$ is selected and in `anc[x]`. Confirmed by `480/480` exact matches against independent $b!$ enumeration.
- **Integer overflow:** Worst-case cost is $6.3625 \times 10^{13} \ll \text{LLONG\_MAX}$ ($9.22 \times 10^{18}$); all intermediate products (`O * W`, `ao * bw <= 1.25e14`, `windowDP`/`slotDP` states) fit safely in `int64_t`.

---

## 4. Adversarial Suite Design & Repair-Path Coverage

Created `experiments/verification/gen_adversarial.py` covering **all 20 structured adversarial families** (`deep_unlock`, `overlap_prereq`, `competing_prereq`, `near_smith`, `one_mega_out`, `zero_out_readers`, `staircase`, `hall_saturated`, `narrow_windows`, `dense_closure`, `sparse_high_gain`, `gain_risk_corr`, `cost_vs_collab`, `uniform_obj`, `zero_qg_init`, `max_int_params`, `cost_eq_b`, `multi_min_cost`, `weak_modules`, `misleading_greedy`) with planted witnesses first and explicit budget provenance tracking (`proven_minimum`, `explicit_witness`, `planted_permutation`, `approximate_solver`).

- **Frozen Manifest (`experiments/verification/adversarial_manifest.json`):**
  - `adv-small` (40 cases, $N \in \{8, 14\}$): **proven minimum** budgets certified by exact subset DP (`solver-budget/oracle.cpp`).
  - `adv-tight` (40 cases, $N \in \{100, 300\}$): **planted permutation** budgets ($B = \text{Cost}(\pi^*)$, zero circularity with `solver-merged`).
  - `adv-fresh` (20 cases, $N = 500$, seed `901`): **reserved fresh held-out validation suite** (never used for tuning).

### First-Feasible Source Coverage: Existing `release` vs New `adv-tight`
Measured via `check_release_repair_usage.py` (`SB_NOIMPROVE=1`, `results/repair_usage_release.json` & `results/repair_usage_adv_tight.json`):

| Suite | Total | `exact` | `edf` | `edf-smith` | `smith` | `greedy` | `closure` | `repair` | `anneal` | Max $t_{\text{feas}}$ |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `release` (existing) | 200 | 40 | 141 | 9 | 0 | 10 | **0** | **0** | **0** | 0.0387 s |
| `adv-tight` (new 20-fam) | 40 | 0 | 11 | 4 | 11 | 4 | **2** | **6** | **2** | 0.6781 s |

This independently confirms that the 200-case release suite **never exercises `costRepair`, `windowDP`, `slotDP`, `closureGreedy`, or cost ILS**, whereas `adv-tight` exercises every stage of the pipeline—and exposed the `weak_modules` blind spot where `fb` failed and `an`'s 24-step Sidney lookahead had to rescue feasibility.

---

## 5. Newly Discovered Weaknesses & Improvement Targets

1. **High-Impact Time Leak in `fb::run` (`main.cpp:928–931`):**
   - When `best.has` is already `true` (e.g., `greedy` solved `adv_dense_closure_n500` in `0.0396 s`), `if (!best.has || elapsed() < cutoff * 0.2)` still invokes `closureGreedy(true, g, 0, cutoff)` with the **full `cutoff` (4.05 s)** instead of capping it at `cutoff * 0.2` (or skipping when `best.has` on dense DAGs). On `dense_closure_m5000_n500`, this burned **1.70 s** inside `fb` (`fb_end = 1.739 s`, `sa_start = 1.816 s`), cutting SA time from ~4.3 s to ~2.6 s.
   - *Action for Agent 1 / Integration:* Pass `best.has ? min(cutoff, cutoff * 0.2) : cutoff` (or skip `closureGreedy` when `best.has` is already found and `M > 1500`).
2. **Multi-Level Module Feasibility Gap (`weak_modules`, `deep_unlock`):**
   - `fb::closureGreedy` extends `A` by only 1 hop of direct successors (`main.cpp:415–417`), missing multi-hop unlocked clusters in `weak_modules` (where `fb` failed on both $N=100$ and $N=300$ at `TL=1.0` and was rescued by `an`'s 24-step priority-queue lookahead).
   - `fb`'s ILS kicks (`L <= 3`) and `costDescent` (`L <= 4`) cannot move 6–25 agent unlock modules intact (`stress_deepunlock_n500_s7` still fails `0/3`).
   - *Action for Agent 1:* Adopt a multi-hop Sidney-style priority-queue closure expansion (or module-level block moves) inside `fb`.
3. **Missing Internal Deadline in `fb::greedyConstruct` (`main.cpp:323–384`):**
   - Unlike `fb::closureGreedy` and `an::greedyConstruct`, `fb::greedyConstruct` has no `deadline` check. Low practical risk because `slackFilter` is exact, but trivial to harden.
4. **Static `Hest` in `an::buildNeighbours` (`main.cpp:1326–1356`):**
   - `nbSucc` and `nbPred` weights use a single static `Hest` computed before SA and never refreshed as `G` evolves (particularly suboptimal when `Q + G` starts at `0` in `zero_qg_init` or climbs sharply in `sparse_high_gain`).
5. **Cross-Machine Drift in `MERGED_DETERMINISTIC=1`:**
   - Work-clock weights calibrated on the reference 4-CPU container overshoot real time on slower CPUs (this 2.30 GHz Xeon VM), hitting the `4.55 s` hard wall on **9/9** idle $N=500$ instances at `2.47–4.36` work-seconds and truncating SA cooling (`−0.821` pts on `release_risk_n500`). Keep `MERGED_DETERMINISTIC=1` strictly opt-in for local replay.

---

## 6. Performance, Phase Timing & Contention Audit (`results/perf_and_timeout_audit.json`)

Measured across 9 worst-case $N = 500$ instances (`max_int_params`, `dense_closure` $M=5000$, `staircase`, `deep_unlock`, `misleading_greedy`, `hall_saturated`, `release_mixed`, `release_risk`, and adversarial `staircase_infeasible_B`):

| Regime | Cases | Timeouts (>5s) | Min Wall | Median Wall | Max Wall | Margin to 5.0 s | Max Teardown | Peak RSS |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `MERGED_TL=0` (parse + setup) | 9 | 0 | 0.051 s | 0.067 s | 0.092 s | 4.909 s | 0.010 s | 10.1 MiB |
| Quiet Sequential Wall (`4.4 s`) | 9 | **0** | 4.409 s | 4.410 s | **4.440 s** | **0.560 s** | 0.009 s | 10.1 MiB |
| Quiet Sequential Det (`4.4 s` work) | 9 | **0** | 4.558 s | 4.559 s | **4.560 s** | **0.440 s** | 0.010 s | 10.2 MiB |
| 2× CPU Contention Wall (4 spinners / 2 vCPU) | 4 | **0** | 4.413 s | 4.419 s | **4.420 s** | **0.581 s** | 0.014 s | 10.0 MiB |
| 4× CPU Contention Wall (8 spinners / 2 vCPU) | 4 | **0** | 4.422 s | 4.435 s | **4.471 s** | **0.529 s** | 0.021 s | 10.1 MiB |
| 2× CPU Contention Det (4 spinners / 2 vCPU) | 4 | **0** | 4.563 s | 4.566 s | **4.603 s** | **0.397 s** | 0.016 s | 10.1 MiB |

- **Cutoff Verdict:** The default `4.4 s` wall-clock cutoff (plus up to `0.05 s` final descent in `runSA`) is **appropriate and safe**, maintaining **> 0.52 s** of headroom to the 5.0 s limit even under 4× CPU oversubscription and on adversarial infeasible staircase inputs (`staircase_infeasible_B_n500`: `4.409 s` quiet, `4.435 s` under 4× load).

---

## 7. Verification of Historical Claims (`results/historical_claims_audit.json`)

| Historical Claim | Source | Independent Recalculation Verdict |
|---|---|---|
| Release total on latest P2 build = `9242.5329` (200/200, max `4.418 s`) | `ab_p2/release_final.json` | **Confirmed:** `9242.5328675963`, 200/200 valid, max `4.4184 s`. |
| Different pre-P2 release totals (`9242.85`, `9243.56`, `9242.56`) | `release_per_instance.csv`, `ab_review_fixes/release_new.json`, `RESULTS.md:120,174` | **Discrepancy clarified:** `e54d078` CSV = `9242.8538`; `540dd35` `release_new.json` = `9243.5621`; `9242.56` (cited as pre-P2 baseline in `RESULTS.md:174`) has **no committed raw JSON**. Relative to `release_new.json`, `release_final.json` is `−1.0293` (cost `−0.0017`, gain `−0.0762`, risk `−0.2607`, mixed `−0.6908`), consistent with single-run wall-clock noise. |
| `"N = 30 (both families): 0 (the exact path decides)"` | `RESULTS.md:145` | **False explanation:** `main.cpp:912` restricts exact search to **`N <= 9`**. All 60 `N=30` runs in `moves_gain_risk.txt` tied with `0.0000000000` spread because SA converged identically, not because `exactSmall()` ran. |
| P2 moves (`rev` + `nbPred`) gain on `risk N=500` vs dips on `gain N=80,160` | `ab_p2/moves_gain_risk.txt`, `moves_baseline_rerun.txt` | **Partially confirmed with caveat:** `risk N=500` = `+0.0422 ± 0.0147` (22W/8L). Raw `gain N=160` = `−0.0403 ± 0.0230` and `gain N=80` = `−0.0358 ± 0.0324`; averaging with `old2` (only rerun on gain N=80/160) gave `−0.0266` and `−0.0261`, within baseline rerun noise (`−0.0274`, `−0.0194`). Overall 240-run delta = `−0.0018 ± 0.0057` (indistinguishable from zero). |
| Release suite exercises budget repair | `RESULTS.md`, `FINAL_REVIEW.md` | **Confirmed FALSE for release:** **0/200** release instances invoke `repair`, `closure`, or `ILS` (`exact=40, edf=141, greedy=10, edf-smith=9`). |
| `det_all.txt`: 24/24 quiet identical; under load 22 hit safety stop, 8 differed, max `4.586 s` | `RESULTS.md:116–117`, `det_all.txt` | **Minor count discrepancy:** Quiet `24/24` identical **confirmed**; under load **21/24** (not 22) hit wall ≥ 4.550 s (plus `mixed-n500` at 4.502 s), **8/24** differed, max `4.586 s`, including **1 validity loss** (`unlock_n200_s1_ut`: `yes → no`). |
| `indep_tight`: merged `45/48` valid (failing only `stress_deepunlock_n500_s7`) | `reviews/tests/indep_tight/results.txt` | **Confirmed:** `final` 45/48 (`24.7022` mean), `pre` 45/48 (`24.7295`), `orig` 45/48 (`24.7354`); all 3 missed only `stress_deepunlock_n500_s7` (seeds 1–3). |
| Did historical ablations depend on `MERGED_NOFB`? | Repo-wide search | **Confirmed NO:** No committed ablation used `MERGED_NOFB`; the bug was latent and affects diagnostic-dependent `MERGED_NOFB=1` ablations. |

---

## 8. Ranked Candidate Comparison (Full-Duration 4.4 s Sequential Paired Runs)

All candidates were compiled identically (`g++ -O2 -std=c++17 -Wall -Wextra`) into separate executables and executed sequentially with `--alternate-order`, `--timeout 5.0`, `--seeds 1`, and official `files/local_scorer.cpp` ground truth. Raw machine-readable JSONs (with reproducibility manifests, binary/source SHA-256s, phase timings, and per-instance rows) are stored under:
- `experiments/verification/results/eval_5solvers_core/{smoke,development,holdout}.json`
- `experiments/verification/results/eval_tight_fresh/{indep_tight,adv_fresh_n500}.json`

### 8.1 Overall Candidate Ranking (Across 70 Full-Duration Cases)

| Rank | Candidate | `smoke` (6) | `dev` (16) | `holdout` (12) | `indep_tight` (16) | `adv_fresh_n500` (20) | Shared Valid | Shared Total (70) | Max Wall | Peak RSS |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| **1** | **`merged`** (current `main` + diag fix) | 6/6 · 106.243 | 16/16 · 740.160 | 12/12 · 540.845 | **15/16** · 393.507 | **20/20 · 476.787** | **69 / 70** | **2257.542** | 4.441 s | 10.08 MiB |
| 2 | `anneal` (`solver-anneal/main.cpp`) | 6/6 · 106.243 | 16/16 · 740.484 | 12/12 · 541.018 | 15/16 · 394.389 | 19/20 · 465.169 | 68 / 70 | 2247.303 | 4.430 s | 7.88 MiB |
| 3 | `budget` (`solver-budget/main.cpp`) | 6/6 · 106.243 | 16/16 · 736.465 | 12/12 · 537.643 | 15/16 · 387.139 | *(not run)* | 49 / 50 | *(1767.491 / 50)* | 4.411 s | 12.15 MiB |
| 4 | `path` (`solver-path/main.cpp`) | 6/6 · 106.243 | 16/16 · 737.641 | 12/12 · 538.821 | 13/16 · 348.769 | 16/20 · 388.677 | 63 / 70 | 2120.152 | 4.417 s | 5.62 MiB |
| 5 | `exact` (`solver-exact/main.cpp`) | 6/6 · 106.243 | 16/16 · 734.955 | 12/12 · 535.287 | *(not run)* | *(not run)* | 34 / 34 | *(1376.486 / 34)* | 4.411 s | 5.88 MiB |

*(0 timeouts, 0 crashes, 0 memory-limit violations, and 0 infrastructure errors across all 278 full-duration trials; `smoke` includes 1 valid-zero fixture correctly distinguished from invalid outputs.)*

### 8.2 Paired Differences (`merged` Minus Each Competitor)

| Suite | Comparison | Total Δ | Mean Δ ± SE | Bootstrap 95% CI | Median Δ | W / L / T | Validity (+/−) | Worst Regression |
|---|---|---:|---:|---|---:|---:|---:|---|
| `development` (16) | `merged − anneal` | −0.3232 | −0.0202 ± 0.0269 | [−0.0801, +0.0230] | 0.0000 | 4 / 3 / 9 | +0 / −0 | −0.3588 (`mixed-n500-s3104`) |
| `development` (16) | `merged − path` | **+2.5191** | +0.1574 ± 0.0696 | **[+0.0508, +0.3085]** | +0.0061 | 8 / 0 / 8 | +0 / −0 | 0.0000 |
| `development` (16) | `merged − budget` | **+3.6951** | +0.2309 ± 0.0966 | **[+0.0656, +0.4349]** | +0.0012 | 9 / 0 / 7 | +0 / −0 | 0.0000 |
| `development` (16) | `merged − exact` | **+5.2052** | +0.3253 ± 0.1392 | **[+0.0932, +0.6096]** | +0.0511 | 10 / 0 / 6 | +0 / −0 | 0.0000 |
| `holdout` (12) | `merged − anneal` | −0.1734 | −0.0144 ± 0.0147 | [−0.0441, +0.0102] | 0.0000 | 5 / 3 / 4 | +0 / −0 | −0.1457 (`mixed-n500-s89003`) |
| `holdout` (12) | `merged − path` | **+2.0234** | +0.1686 ± 0.0877 | **[+0.0247, +0.3465]** | +0.0418 | 7 / 1 / 4 | +0 / −0 | −0.1862 (`gain-n120-s87002`) |
| `holdout` (12) | `merged − budget` | **+3.2014** | +0.2668 ± 0.1086 | **[+0.0786, +0.4840]** | +0.0867 | 6 / 1 / 5 | +0 / −0 | −0.0018 (`cost-n500-s86003`) |
| `holdout` (12) | `merged − exact` | **+5.5573** | +0.4631 ± 0.1767 | **[+0.1477, +0.8131]** | +0.1577 | 8 / 0 / 4 | +0 / −0 | 0.0000 |
| `indep_tight` (16) | `merged − anneal` | −0.8822 | −0.0551 ± 0.0460 | [−0.1519, +0.0273] | 0.0000 | 4 / 7 / 5 | +0 / −0 | −0.4057 (`stress_rand_n200_s7_it`) |
| `indep_tight` (16) | `merged − budget` | **+6.3677** | +0.3980 ± 0.2644 | [−0.0111, +0.9522] | 0.0000 | 6 / 5 / 5 | +0 / −0 | −0.5655 (`local_mixed_n500_s9_it`) |
| `indep_tight` (16) | `merged − path` | **+44.7376** | +2.7961 ± 1.0257 | **[+1.1067, +4.9541]** | +1.0228 | 14 / 0 / 2 | **+2 / −0** | 0.0000 |
| `adv_fresh_n500` (20) | `merged − anneal` | **+11.6174** | +0.5809 ± 0.5348 | [−0.0104, +1.7068] | 0.0000 | 9 / 6 / 5 | **+1 / −0** | −0.2634 (`adv_dense_closure_n500_s901`) |
| `adv_fresh_n500` (20) | `merged − path` | **+88.1099** | +4.4055 ± 1.3839 | **[+2.0984, +7.1727]** | +1.6005 | 16 / 1 / 3 | **+4 / −0** | −0.0000 (`adv_max_int_params_n500_s901`) |

### 8.3 Diagnostic Confirmation of Weakness #1 in Live Comparison
Notably, the single largest score loss of `merged` vs `anneal` on `adv_fresh_n500` is **`−0.2634` on `adv_dense_closure_n500_s901`**—directly corroborating §5 Weakness #1, where `fb::closureGreedy` burned `1.70 s` after `greedy` had already achieved feasibility at `0.040 s`. Meanwhile, on `adv_deep_unlock_n500_s901`, `fb` rescued feasibility where `anneal` and `path` both scored `0`, delivering `+10.7034` points.

---

## 9. Integration Readiness & Final Submission Recommendation

1. **Recommended Contest Submission Today:** Submit `solver-merged/main.cpp` from branch `optimization/verification-and-integration` (identical contest behavior to `c34e471`, with the minimal verified diagnostic fix in `fb::loadInstance()` + `envFlag()`). It achieves the highest validity (**69/70** across all 5 full-duration suites, **20/20** on fresh $N=500$ adversarial families, **200/200** on release), the highest aggregate points (**2257.54** vs `anneal` `2247.30` and `path` `2120.15`), **0** sanitizer findings, **0** oracle mismatches, and **> 0.52 s** margin to the 5.0 s wall-clock limit even under 4× CPU oversubscription.
2. **Do Not Merge to `main` Without Separate User Authorization.** All changes remain isolated on `optimization/verification-and-integration`.
3. **Evaluating Future Candidates (Agent 1 Feasibility / Agent 2 Score / Combined):** Once new candidate patches or binaries arrive, run one turnkey command to compile identically and compare against `solver-merged/main.cpp` across all suites:

```bash
python3 experiments/verification/evaluate_candidates.py \
  --candidate main=solver-merged/main.cpp \
  --candidate feas=/path/to/feas_main.cpp \
  --candidate score=/path/to/score_main.cpp \
  --candidate combined=/path/to/combined_main.cpp \
  --stage full --seeds 1,2,3 --include-release \
  --out-dir experiments/verification/results/next_comparison
```

