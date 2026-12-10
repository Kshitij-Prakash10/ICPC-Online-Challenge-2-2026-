# Exact window solver

The standalone C++17 entry point is `main.cpp`. The solver seeds from propagated earliest deadlines, Smith's ratio order and a prefix constructor guided by an admissible pairwise cost bound. It applies insertion and intact-block moves, optimizes minimum cost exactly inside windows of 10–14 jobs, and exhaustively searches full-score windows of six jobs. At up to nine jobs it searches the whole order with the independent score evaluator and budget lower bound. When heuristics fail to find a budget-feasible order at up to 19 jobs, it also tries exact minimum-cost subset DP on the whole instance.

## Verification

- Both examples matched the reference scorer at **14.0714859355** and **0.1836316438**.
- Across 96 seeded instances, **2,079** exact minimum-cost windows agreed with exhaustive enumeration. Of those, 1,096 lowered cost relative to the starting structural order.
- Whole-instance full-score enumeration agreed with independent permutation enumeration on all **96** cases. Debug verification also checked accepted rotations against full recomputation.
- The production build found valid orders for four fresh N=500 instances under the local 5-second timeout. Total **178.340714** points, with **4.427 seconds** maximum observed runtime.

## Equal-time ablation

Both builds use a 300 ms internal limit and identical seed construction. The baseline uses insertion, short-block search and perturbation. The exact version adds minimum-cost window optimization and six-job full-score window searches. The ablation measures the combined contribution of those two exact methods.

| Build | Generated valid | Generated points | Median wall time | Max wall time |
|---|---:|---:|---:|---:|
| Insertion and blocks | 16/16 | 759.014254 | 0.305 s | 0.345 s |
| With exact windows | 16/16 | 764.105634 | 0.305 s | 0.347 s |

The exact variant gained **5.091380** points overall in this run. Per-family changes were +0.510 cost, +6.978 collaboration, −0.976 risk and −1.420 mixed. Its best case gained +4.471 on collaboration at N=500 and its largest loss was −0.840 on mixed at N=120. A local microbenchmark ran 100 unconstrained windows for each width. The 10-, 12- and 14-job means were approximately 0.022, 0.091 and 0.887 ms, respectively. Width 14 was the largest measured. Its worst call took 33 ms under shared load, so the solver checks elapsed time inside DP as well as between windows.

Lower token cost can reduce score. For a two-job example with total capability 2, L0=1, input/output prices 1, outputs 9 and 0, and B=100, the order 1→2 costs 20 and the reverse costs 11. If S₁₂=100 and S₂₁=0, with zero risk, the expensive order scores about 81.87 and the minimum-cost order about 1.76. The solver compares true score before promoting a feasible order to the incumbent. On large tight instances, the bounded search may still fail to find a budget-feasible permutation. The measurements above use synthetic families and a shared host.

## Reproduce

Set `REF` to a checkout of the challenge repository at commit `51efa035d9295ea81ec16e989ab616985beba902`. From this directory:

```sh
g++ -O2 -std=c++17 -Wall -Wextra -Wpedantic main.cpp -o /tmp/icpc-solver-exact
g++ -O2 -std=c++17 -Wall -Wextra -Wpedantic window_test.cpp -o /tmp/icpc-window-test
/tmp/icpc-window-test
g++ -O2 -std=c++17 "$REF/files/local_scorer.cpp" -o /tmp/icpc-exact-scorer
g++ -O2 -std=c++17 -DSEARCH_MS=300 main.cpp -o /tmp/icpc-window-300
g++ -O2 -std=c++17 -DSEARCH_MS=300 -DDISABLE_WINDOW main.cpp -o /tmp/icpc-insertion-300
python3 benchmark.py --readme "$REF/README.md" --scorer /tmp/icpc-exact-scorer /tmp/icpc-insertion-300 /tmp/icpc-window-300
python3 benchmark.py --readme "$REF/README.md" --scorer /tmp/icpc-exact-scorer --sizes 500 --seed 741488 -- /tmp/icpc-solver-exact
```
