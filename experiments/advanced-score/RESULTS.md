# Score-search experiments

Baseline revision `c34e471ca863633ec0ee42c1e58a37d6cd19bb7f`.
Both solvers were built as standalone C++17 with GCC 14.2.0 at `-O2 -Wall -Wextra`. Runs used a shared AMD EPYC 7763 host with a two-CPU quota. Paired candidates ran sequentially in alternating order. The reference scorer supplied all scores. Figures describe the generated cases and observed runtime.

## Recommended change

The production change recognizes a unique schedule when all propagated position windows are singletons. At that point a successful EDF completion fixes every slot. It is the only structurally valid order, regardless of gain, risk, or cost. Independently evaluate its budget and return it before allocating annealing neighbors or running seed construction. Explicit self-tests still exercise the full path.

On the 500-agent maximum-cost smoke case the shortcut reduced elapsed time from **4.421 s to 0.375 s**, with the same **18.4123844430** points. All six smoke fixtures had identical valid scores across both builds. An independent check reproduced the timing reduction and found byte-identical valid output on 12 deterministic replay pairs. It also verified a 17-agent unique order with zero quality and cost exactly equal to budget. The raw paired smoke results are in `data/smoke.json`.

## Search findings

The baseline samples heavily from random single-agent insertion, block shifts and restricted directed arcs. In an instrumented short screen, incoming and outgoing arcs supplied **31%** of incumbent promotions on the six 500-agent instances with **20%** of attempts. **17.5%** of those arc proposals were structurally legal. Several large gain and risk runs kept their constructor incumbent through the first half of cooling. The counters, score trajectory and sampled proposal times are archived with the results. Instrumentation changes the trajectory, so paired score comparisons used separate builds. [Profile data](data/profile.json)

| Move at N=500 | Structural acceptance | SA acceptance among feasible proposals | Incumbent updates |
|---|---:|---:|---:|
| Adjacent swap | 92.6% | 20.8% | 728 |
| Insertion | 46.0% | 21.6% | 678 |
| Block relocation | 30.8% | 22.3% | 319 |
| Directed arc | 17.5% | 35.1% | 854 |
| Nonadjacent swap | 39.6% | 18.3% | 117 |
| Reversed block | 45.4% | 18.2% | 84 |

The main experiments used four approaches.

1. Lower the initial temperature while holding the terminal temperature fixed, or reheat once from the incumbent.
2. Rebuild incoming and outgoing lists using current quality, adapt operator weights to incumbent improvements, or use an explicit swap to realize an attractive directed arc without shifting the intervening jobs.
3. Polish an incumbent with deterministic insertion, intact-block relocation, or exchange of two separated equal-length blocks. The exchange of A M B to B M A preserves internal direction and the middle positions. Its cost change is the sum of three inverted block-pair costs. It checks moved jobs' windows, A's successors in the crossed range and B's predecessors in the crossed range.
4. Cache the immutable order after a rejection streak using prefix agent masks, cost sums and shift-window violations. A long middle range can then be checked with a bitset intersection and prefix differences. Separately enumerate a seven-job window under all precedence, window and budget constraints. The window contributes only its internal pair cost and the directed arcs that touch it. The enumeration compares the exact log score including both boundary arcs.

Directed path exchange follows the orientation-preserving idea studied for the Sequential Ordering Problem by Gambardella and Dorigo. The exact window uses exhaustive constrained repair. With a fixed exterior, moving its internal jobs cannot change the orientation of any pair involving an exterior job. Adaptive weights were inspired by performance-based operator selection in adaptive large neighborhood search. [SOP local search](https://doi.org/10.1287/ijoc.12.3.237.12636) · [Adaptive large neighborhood search](https://doi.org/10.1287/trsc.1050.0135)

## Score comparisons

All 16 cases stayed valid in every short-screen variant. These screens use a shortened 0.75-second search. Each table entry is a paired mean difference in points against the contemporaneous original binary.

| Experiment | Mean points per instance |
|---|---:|
| Original binary versus itself | +0.11124 |
| Initial temperature ×0.50 | +0.09556 |
| Initial temperature ×0.30 | +0.08679 |
| Initial temperature ×0.16 | +0.05403 |
| 8% systematic relocation finish | −0.11178 |
| 8% finish with block exchange | −0.11322 |
| Current-quality neighbor lists | −0.04023 |
| Directed arc swaps | +0.00140 |
| Adaptive operator weights | −0.10886 |
| Reheat from the incumbent | −0.19638 |
| 25 ms relocation and exchange finish | −0.05577 |
| 40 ms exact window finish | −0.07563 |
| Lazy range index | −0.03255 |
| Range index + arc swaps + exact window finish | +0.04029 |

The strongest combination from the second screen went to full-duration confirmation on a fresh 16-case set, generated with the preselected `confirm` seeds. The original scored **619.878423** and the initial combination scored **619.720356**. Both were valid in all 16 runs. The combination won seven cases, lost six and tied three. Its mean was **−0.009879** with an instance bootstrap interval of **−0.062081 to +0.038984**. Its worst loss was **−0.262926** on gain-n500-s684201. The largest increase was **+0.206993** on rand-n500-s690704. Measured maximum runtimes were 4.440 s for the original and 4.433 s for the combination. Peak RSS was 10,300 KiB and 10,340 KiB respectively. The initial combination also lost both extra seeded comparisons on each of the preselected 500-agent gain and risk cases.

### Correction and retest

The window oracle exposed a wrong index in the initial exact-window experiment. The recursive cost calculation indexed global agent attributes by the local bit number. The score comparison also assigned the same positive infinity to all improvements from a zero-quality order. The correction uses the actual global job ID for output length and input price and compares full log-score keys, including when initial quality is zero. The independent incumbent validator checked every emitted order in the initial tests. Treat results involving the initial window option as evidence about the original experimental binary.

The corrected combination scored **249.627466** on eight large cases at the default cutoff. The original scored **249.719096**. Both were valid on all eight. The paired mean change was **−0.011454**, with an interval of **−0.058139 to +0.033505**. Three cases improved, four declined, and one tied. The worst loss was **−0.138570** on mixed-n500-s686201. The corrected configuration reached **4.423 s** maximum wall time and **10,340 KiB** peak RSS in this run.

The corrected differential tests reconstructed 1,759,492 ordinary proposals, checked 117,694 destinations in the deterministic sweeps and enumerated 99,360 window permutations. All three checks found zero mismatches. The seven instances included a zero-quality EDF start for which the oracle found a positive-quality optimum, directed matrices, zero outputs and constrained windows. All seven final schedules passed the reference scorer. A separate exact oracle found optimal outputs on 368 small instances under both the exact and forced-heuristic paths, including proven minimum-cost budgets. [Differential log](data/differential-fixed.txt) · [Small exact oracle log](data/small-oracle.txt) · [Corrected paired results](data/corrected-confirmation.json)

Keep the current score-search defaults. The forced-schedule shortcut has a separate proof and timing check. The full-duration score findings apply to the measured synthetic cases.

## Reproduction

Run the following from the repository root. The experiment patch targets the pinned baseline source.

```bash
work=$(mktemp -d)
mkdir -p "$work/solver-merged"
git show c34e471:solver-merged/main.cpp > "$work/solver-merged/main.cpp"
cp "$work/solver-merged/main.cpp" "$work/baseline.cpp"
patch -s -d "$work" -p1 < experiments/advanced-score/score-experiments.patch
g++ -std=c++17 -O2 -Wall -Wextra "$work/baseline.cpp" -o "$work/baseline"
g++ -std=c++17 -O2 -Wall -Wextra "$work/solver-merged/main.cpp" -o "$work/experimental"
g++ -std=c++17 -O2 -Wall -Wextra solver-merged/main.cpp -o "$work/candidate"
python3 evaluator/benchmark.py self-test
python3 experiments/advanced-score/compare.py --suite smoke \
    --work "$work/smoke-run" --json "$work/smoke.json" \
    --binary base="$work/baseline" --binary candidate="$work/candidate" \
    --variant baseline:base --variant candidate:candidate
python3 experiments/advanced-score/compare.py --suite confirm \
    --work "$work/confirm-run" --json "$work/confirm.json" \
    --binary base="$work/baseline" --binary experiment="$work/experimental" \
    --variant baseline:base \
    --variant combo:experiment:ANNEAL_MOVE_INDEX=1,ANNEAL_ARC_SWAP=1,ANNEAL_POLISH_SECONDS=0.04,ANNEAL_POLISH_WINDOW=7
patch -s -d "$work" -p1 < experiments/advanced-score/score-window-fix.patch
g++ -std=c++17 -O2 -Wall -Wextra "$work/solver-merged/main.cpp" -o "$work/corrected"
g++ -std=c++17 -O2 files/local_scorer.cpp -o "$work/scorer"
python3 experiments/advanced-score/check_experiments.py "$work/corrected" "$work/scorer" "$work/differential"
python3 experiments/advanced-score/compare.py --suite confirm \
    --match gain-n500 --match risk-n500 --match mixed-n500 --match cost-n500 \
    --match riskgain-n500 --match sparsegain-n160 --match entangled-n160 --match rand-n500 \
    --work "$work/corrected-run" --json "$work/corrected-confirmation.json" \
    --binary base="$work/baseline" --binary experiment="$work/corrected" \
    --variant baseline:base \
    --variant corrected:experiment:ANNEAL_MOVE_INDEX=1,ANNEAL_ARC_SWAP=1,ANNEAL_POLISH_SECONDS=0.04,ANNEAL_POLISH_WINDOW=7
```

The other trial variants and parameters are in the JSON metadata. The two screens used earlier versions of the experimental source. Use the binary hashes in each artifact to identify its executable configuration. The forced-schedule shortcut, initial combination and corrected combination have separate build paths.
