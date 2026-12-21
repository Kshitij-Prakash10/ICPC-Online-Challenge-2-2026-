# Independent Verification, Adversarial Testing & Integration Harness

This directory (`experiments/verification/`) houses the independent correctness audit,
diagnostic regression suite, 20-family adversarial generator, exact C++ differential
oracle, performance/contention profiler, historical-claims verifier, and single-command
paired candidate comparison framework for **ICPC Online Challenge 2 (2026) — Problem A**.

## Quick Single-Command Candidate Evaluation (For Future Solvers)

To compile and compare any set of solver candidates sequentially under identical compiler
flags (`g++ -O2 -std=c++17 -Wall -Wextra`), alternating execution order, paired seeds,
official `files/local_scorer.cpp` ground truth, phase diagnostics, validity transitions,
and 95% confidence intervals:

```bash
python3 experiments/verification/evaluate_candidates.py \
  --candidate main=solver-merged/main.cpp \
  --candidate feas=/path/to/feasibility_candidate.cpp \
  --candidate score=/path/to/score_candidate.cpp \
  --candidate combined=/path/to/combined_candidate.cpp \
  --stage full \
  --seeds 1,2,3 \
  --out-dir experiments/verification/results/candidate_eval
```

- Pass `--stage screen --tl 1.0 --seeds 1` for fast initial screening before full 4.4 s confirmation.
- Add `--include-release` to include all 200 frozen `evaluator/seeds.json` release instances.
- Pass `--deterministic` to evaluate under `MERGED_DETERMINISTIC=1` work budgets.
- Both `.cpp` source files (compiled identically) and prebuilt executables are supported.

## Tooling Inventory

| File | Purpose |
|---|---|
| `AUDIT_REPORT.md` | Full current-main correctness, timing, historical-claim, and candidate-ranking report + submission recommendation. |
| `test_flags_and_diagnostics.py` | Regression suite testing combinations of `MERGED_NOFB`, `MERGED_LOG`, `SB_NOEXACT`, `SB_NOIMPROVE`, `MERGED_DETERMINISTIC`, and `MERGED_SEED` against `local_scorer.cpp`. |
| `deep_oracle_test.cpp` | Direct C++ differential oracle (ASan/UBSan-clean) verifying `fb::edfComplete`, `an::edfComplete`, `fb::slackFilter`, `fb::buildBound`, exact optimality of `fb::windowDP` & `fb::slotDP` against $b!$ enumeration, and exhaustive legality/deltas of all `fb` & `an` moves. |
| `gen_adversarial.py` | 20-family independent adversarial generator (planted witnesses first, explicit budget provenance labels: `proven_minimum`, `explicit_witness`, `planted_permutation`, `approximate_solver`). |
| `oracle_and_metamorphic.py` | Exhaustive $N \le 9$ oracle checks, exact subset-DP ($N=12..18$) tight-budget checks, and 5 metamorphic relations (ID relabeling, transitive closure edges, whitespace, decimal formatting, analytic fixed-cost scaling). |
| `perf_and_timeout_audit.py` | Phase timing breakdown, parse/setup overhead (`MERGED_TL=0`), staircase-deadline stress, peak RSS, and isolated 2× / 4× CPU contention timeout audit. |
| `check_release_repair_usage.py` | Measures first-feasible source distribution across evaluator and adversarial suites to quantify repair-path coverage. |
| `verify_historical_claims.py` | Recalculates historical totals and ablations directly from raw committed CSV/JSON/TXT artifacts. |
| `evaluate_candidates.py` | Single-command multi-suite paired candidate comparison and ranking tool. |
| `adversarial_manifest.json` | Frozen manifest of the 100 generated adversarial instances (40 small exact-DP, 40 large tight $N=100,300$, 20 fresh held-out $N=500$). |
| `results/` | Raw machine-readable JSON/log evidence for every verification run. |

## Reproducing All Verification Checks

```bash
# 1. Build fixed solver, scorer, and exact oracle
mkdir -p /tmp/icpc-verif
g++ -O2 -std=c++17 -Wall -Wextra solver-merged/main.cpp -o /tmp/icpc-verif/merged
g++ -O2 -std=c++17 files/local_scorer.cpp -o /tmp/icpc-verif/scorer
g++ -O2 -std=c++17 solver-budget/oracle.cpp -o /tmp/icpc-verif/oracle

# 2. Evaluator self-test (verifies pinned scorer, fixtures, timeouts, crashes)
python3 evaluator/benchmark.py self-test

# 3. Flag & diagnostic regression test (covers MERGED_NOFB bug + 340+ flag combinations)
python3 experiments/verification/test_flags_and_diagnostics.py \
  --bin /tmp/icpc-verif/merged --scorer /tmp/icpc-verif/scorer

# 4. C++ deep differential oracle under ASan + UBSan
g++ -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=c++17 -Wall -Wextra \
  experiments/verification/deep_oracle_test.cpp -o /tmp/icpc-verif/deep_oracle_san
/tmp/icpc-verif/deep_oracle_san

# 5. Small-N exact oracle, subset-DP tight budgets, and 5 metamorphic tests
python3 experiments/verification/oracle_and_metamorphic.py \
  --bin /tmp/icpc-verif/merged --scorer /tmp/icpc-verif/scorer --oracle /tmp/icpc-verif/oracle

# 6. Historical claims audit from raw files
python3 experiments/verification/verify_historical_claims.py

# 7. Performance, phase timing, and isolated CPU contention audit
python3 experiments/verification/perf_and_timeout_audit.py \
  --bin /tmp/icpc-verif/merged --scorer /tmp/icpc-verif/scorer \
  --json /tmp/icpc-verif/perf.json
```
