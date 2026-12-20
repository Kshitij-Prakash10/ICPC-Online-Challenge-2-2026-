# ICPC Challenge Problem A evaluation

This directory contains an independent evaluator for Multi-Agent Collaboration Routing. It compiles the original C++ reference scorer from commit `51efa035d9295ea81ec16e989ab616985beba902`. Its Git blob hash is `42edb4c1e73c8d1363f08714a721942bdf3e9cbf`. [Pinned reference scorer](https://github.com/Kshitij-Prakash10/ICPC-Online-Challenge-2-2026-/blob/51efa035d9295ea81ec16e989ab616985beba902/files/local_scorer.cpp)

## Run a solver

Python 3.9+, Linux and g++ are required. Build candidate executables with comparable compiler settings. A candidate receives a single instance on stdin and writes its solution on stdout.

```sh
cd evaluator
python3 benchmark.py self-test
python3 benchmark.py run --suite smoke --solver candidate=/absolute/path/to/solver
python3 benchmark.py run --suite holdout --edf \
    --solver first=/absolute/path/to/first \
    --solver second=/absolute/path/to/second \
    --json /tmp/icpc-comparison.json
python3 benchmark.py oracle fixtures/sample2.in
python3 benchmark.py export development /tmp/icpc-development
```

The runner executes each candidate sequentially. Use an otherwise idle machine for timing comparisons. It enforces the supplied 5-second wall-clock limit and measures Linux peak RSS with a small native launcher. Completed runs above 256 MiB receive zero. A timed-out process may lack a peak reading. Runtime includes process launch and a short wait for completion. The reference scorer runs outside the candidate's measured interval. The scorer and baseline use `g++ -O2 -std=c++17 -Wall -Wextra`.

The JSON contains per-instance official score, elapsed time, peak RSS, status and up to 2048 bytes of solver diagnostics. For selection it reports total points with zero for failed cases, valid count including valid zeros, per-family points, maximum and p95 runtime, and paired differences. Timing to first feasible order requires candidate instrumentation. Only compare that metric when both binaries use the same event and timing convention.

## Suites

| Suite | Composition |
|---|---|
| smoke | Both statement samples, forced first job, zero-quality singleton, asymmetric path and the N=500 maximum-cost chain |
| development | 16 instances · four families at N=8, 40, 120 and 500 |
| holdout | 12 instances · four families at N=8, 120 and 500 |
| release | 200 instances · 50 per family with N=8, 30, 80, 160 and 500 |

The development, holdout and release seeds were frozen before candidate comparison. The manifest SHA-256 is `f8598ae41de9ebd0300059ce1cda4545584d001dfdb94f02f0bff51b49b0b004`. Use the development split for tuning, the holdout for a quick paired comparison, and the release suite for a larger validation of a selected candidate. These generators are based on the published scoring rules and are independent of the judge's hidden tests.

All generated precedence arcs follow a planted permutation and its positions fit the generated windows. The smallest cost instances use an exact minimum budget found by enumerating structural permutations. Larger cost instances use the cost of the planted permutation, which guarantees feasibility and may be above the optimum. The gain and risk families use loose budgets and respectively favor high gain or low risk. The mixed family assigns a small margin above planted cost and makes planted high-gain edges risky. Each family includes asymmetric matrices.

## Verification and baseline

The exhaustive oracle checked both sample scores, 14.0714859355 and 0.1836316438. The self-test also checks a compulsory first slot, the zero-capability singleton, an asymmetric path, exact maximum cost of 63,625,000,000,000 at N=500, and budget rejection at one below that cost. The runner self-test covers valid output, invalid output, crashes and timeouts. The scorer expects well-formed contest inputs, so the one-below-maximum test intentionally uses a fixture with no budget-feasible solution to exercise rejection.

The propagated earliest-deadline baseline produced structurally legal orders on all 18 smoke and holdout instances. Its holdout score was **371.2812489471** with **9/12 budget-feasible** outputs. All three cost-family orders exceeded budget. On smoke, it had **66.8482317062 points and 5/6 valid** outputs, with two valid zeros and the expected budget failure on sample 2. See `edf-holdout.json` and `edf-smoke.json` for per-instance results. These baselines quantify the need for separate budget search and leave candidate selection to paired runs.

## Extended verification options

`benchmark.py` preserves its original CLI and frozen `seeds.json` manifest while supporting additional optional flags for paired verification:

- `--suite adv-small|adv-tight|adv-fresh` or `--cases-dir DIR`: evaluate the 20-family adversarial suites (`experiments/verification/gen_adversarial.py`) or any custom directory of `.in` files (such as `reviews/tests/indep_tight/`). `adv-fresh` (20 N=500 cases) is reserved as a fresh held-out validation set.
- `--seeds 1,2,3` and `--repeats K`: run multiple solver seeds and repeated trials per case.
- `--alternate-order`: rotate solver execution order across trials to eliminate sequential drift bias.
- `--log-diagnostics` and `--deterministic`: pass `MERGED_LOG=1` (parsing phase timings such as `first_feasible_t`, `fb_end_s`, `sa_start_s`) and/or `MERGED_DETERMINISTIC=1`.
- `--source NAME=PATH`: embed source-file SHA-256 alongside binary SHA-256, `local_scorer.cpp` hash, `seeds.json` hash, git revision, and compiler version in the JSON `reproducibility` manifest.
- Pairwise summaries include 95% confidence intervals, validity transition counts (`gained_validity` / `lost_validity`), worst regressions, and per-family deltas, while separating `valid-zero`, contestant failures (`invalid`, `timeout`, `crash`, `memory-limit`), and `infrastructure-error`.

