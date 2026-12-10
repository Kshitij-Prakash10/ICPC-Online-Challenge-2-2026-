# solver-local: deterministic insertion + block search, results

All timings come from a **shared 4-CPU machine**: two other agents were benchmarking at the same time (load average about 2.5–3). Solver runs were sequential, one process at a time. The wall-clock figures are full-process times from Python `perf_counter`. Points come from the **unmodified** `files/local_scorer.cpp`. Every number below comes from synthetic planted instances (`gen.py`). None of it estimates the contest score.

## Build and reproduce

```
g++ -std=c++17 -O2 -o solver solver-local/main.cpp          # contest binary (stdin -> stdout)
solver-local/run_tests.sh [BIN_DIR]                          # samples, differential test, fixtures, brute oracle
python3 solver-local/gen.py FAMILY N SEED [PLANTED_OUT] > x.in    # FAMILY = cost|gain|risk|mixed
python3 solver-local/bench.py BIN_DIR INST_DIR out.csv name:VAR=v,... ...   # BIN_DIR has solver + scorer
python3 solver-local/summarize.py out.csv BASELINE_CONFIG
```

The modes are set through environment variables, each optional. The defaults are the contest configuration:

| Variable | Values | Default |
|---|---|---|
| `LOCAL_CUTOFF` | seconds | 4.4 |
| `LOCAL_MAXBLK` | 1 (insertion only) to 4 | 4 |
| `LOCAL_STRAT` | `first` or `best` | `first` |
| `LOCAL_RESTART` | 0 or 1 | 1 |
| `LOCAL_DESCENT` | 0 (seeds + repair only) or 1 | 1 |
| `LOCAL_VERBOSE` | 1 prints statistics to stderr | off |

The generator plants a permutation. It adds forward DAG edges (seed % 4 chooses 0, N, 3N or 5000 edges) and windows containing the planted positions ((seed/4) % 3 chooses wide, 30% width ≤ 20, or 70% width ≤ 5 with 7% fixed). B is at least the planted cost; the cost family uses slack 0 or 0.2% around a near-Smith planted order.

## Correctness

- **Examples:** both README examples pass the scorer: 14.0714859355 and 0.1836316438.
- **Differential move test** (`test_moves 3000 1`): 3000 random instances with N = 2..9 and 12,000 base permutations. Every (start, length 1–4, destination) was rebuilt and fully recomputed:
  - 110,948 legal move deltas were checked: dC, dG and dE exactly, dlog to 1e-9, and `apply()`.
  - 55,479 of them touch an endpoint and 71,900 are adjacent.
  - 800,876 illegal destinations were confirmed illegal.
  - The instances contain 3,868 fixed-position agents.
  - **0 failures.**
  - The test catches mutations: four injected bugs (wrong arc direction, window off by one, dropped closure check, cost off by one) each produced 448 to 3,950 failures.
- **Fixtures** compared with the exhaustive oracle: N = 1 with Q = 0 and with Q > 0, zero quality, Cost = B, the README slack counterexample, zero outputs with ties, and a unique schedule. All 7 match the oracle optimum.
- **Small cases** compared with the exhaustive oracle (`brute.cpp`, every permutation): 160 instances (4 families × N = 2..9 × seeds 0–4, cutoff 0.05 s). All 160 are valid and **all 160 are optimal**.
- **Validity over the whole benchmark:** 0 invalid outputs in 600 dev runs and 200 holdout runs. Every seed was budget-feasible after cost repair, so no feasibility failure was observed.

## Performance

The compiler was g++ 13.3, `-std=c++17 -O2`. Each set below has 4 families × 5 N values.

- **Dev set:** N = 50, 120, 250, 400, 500; seeds 1, 6, 11; 60 instances.
- **Holdout set:** N = 60, 150, 300, 450, 500; seeds 3, 8; 40 instances.

"Total" is the sum of points. The `_R` configurations use the full 4.4 s cutoff. Configurations without `_R` stop at their local optimum.

| config | dev total (60) | holdout total (40) | max wall (s) |
|---|---|---|---|
| planted order (reference, not a solver) | 1664.01 | 1098.36 | – |
| seeds + cost repair only | 1612.54 | 1050.79 | 0.35 |
| insertion, best-improvement | 1666.94 | – | 0.58 |
| insertion, first-improvement | 1666.07 | 1074.12 | 0.34 |
| insertion + blocks, best-improvement | 1684.64 | – | 1.26 |
| insertion + blocks, first-improvement | 1680.15 | 1075.89 | 0.41 |
| insertion + restarts (first) | 1713.14 | 1083.63 | 4.408 |
| blocks + restarts, best-improvement | 1710.43 | – | 4.411 |
| **default: blocks + restarts (first)** | **1722.27** | **1083.76** | **4.411** |

On the holdout the default has a mean wall time of 4.404 s and a maximum of 4.411 s.

**Single descent, insertion alone versus insertion plus blocks:**

- With best-improvement on dev, blocks win 34 cases, lose 3 and gain +17.70 in total.
- With first-improvement on dev, blocks win 30, lose 10 and gain +13.21.
- With first-improvement on holdout the gain is only +1.77.
- **Largest single improvement:** +2.38 points (dev). The worst regression is −0.55 (dev, first-improvement).

**With restarts at equal time (4.4 s):**

- On dev, blocks gain +9.13 over insertion-only restarts.
- On the holdout they gain +0.12, with 5 wins and 4 losses (best +0.26, worst −0.09). That is a tie.
- So the benefit of blocks under restarts is not confirmed on the holdout.

**Strategy:**

- Best-improvement beats first-improvement for a single descent: +4.5 on dev.
- With restarts, first-improvement wins: +11.8 on dev against best-improvement with restarts. Its cheaper descents allow more ILS iterations.
- The deterministic restart strategy (descend every seed, then seeded xorshift ILS kicks accepted only when they improve) adds +42.1 over a single descent on dev and +7.9 on holdout.
- That gain comes at the price of always using the full cutoff, even for tiny N.

**Move-evaluation cost** (N = 500, `LOCAL_VERBOSE=1`, 3 holdout instances, loaded machine):

- Insertion only: 157 to 220 M destinations were evaluated in about 4.3 s, which is roughly 36–50 M/s.
- Blocks up to 4: 70 to 109 M, roughly 16–25 M/s.
- Applying accepted moves and kicks (0.48 to 1.6 M applies) took 0.03–0.09 s in total, about 60 ns each, which is ≤ 2% of the time.
- log1p was called only about 0.5% of the time, because the bound log1p(x) ≤ x prunes the rest.
- Seeds, including the EDF prefix oracle (up to about 3,400 oracle calls), take ≤ 0.16 s. Cost repair takes ≤ 0.25 s.

## Most important failure case

**The planted order beats the solver on gain-driven instances with tight windows or dense DAGs.**

- Holdout total: planted 1098.36 against default 1083.76.
- Worst instances:
  - `gain_150_8`: −3.23
  - `mixed_500_8`: −3.07
  - dev `gain_400_6`: −4.74
  - dev `risk_500_6`: −4.50
- Seed 8 has 70% narrow windows and no DAG. Seed 6 has 3N edges and medium windows.
- The planted high-gain (or low-risk) Hamiltonian path cannot be reassembled from greedy seeds by order-preserving moves of length ≤ 4. These moves stay inside narrow windows, and the ILS kicks are too local.
- This points to arc-based moves such as 2-opt/Or-opt with reversal, or path-reconnecting (assignment/patching) constructions, as the next step for gain and risk.
- The cost-tight family is not affected: the solver beats planted there (dev 223.2 against 204.8; holdout 141.6 against 135.0).
