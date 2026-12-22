# ICPC910 work package 2: directed reconnections (OP_RCN)

Branch `wp2/directed-reconnect` from 3e2f4bb. Frozen code: 52c22a3. File: `solver-merged/main.cpp`.

## What changed

* **OP_RCN** (new operator, appended after OP_REV, default share 0.06 before adaptation). It takes an
  arc x -> y from the existing top-10 lists and installs it with an orientation-preserving 3-opt
  move: two adjacent segments A M become M A. The arc fixes two cuts. The third cut is the best legal,
  budget-feasible one by exact `deltaLog`, which has the same zero-H guard as the SA:
  * R1, x before y: A = gap (x, y), M = [y, k).
  * R2, x before y: A = [k, x], M = gap.
  * R3, y before x: A = [y, k), M = [k, x].

  The caps are |growing segment| <= 32, gap <= 128 and R3 span <= 64. The cost change is
  O(M)W(A) - O(A)W(M) from the prefix sums. Three arcs change, with -1 sentinels at the ends.
  A move is legal iff no reduced edge leads from A to M, every member of A can shift right by |M|,
  and every member of M can shift left by |A|. R1/R2 scan k until the first violation, because
  legality is monotone in k there. The gap's common slack comes from the existing bitsets up to
  MAXL and is scanned lazily beyond that. R3 bounds k by the windows and direct neighbours of y and x,
  then marks every k in a difference array.

  The result is an ordinary type-0 block move with len > MAXL allowed, so applyMove/applyRaw are
  unchanged. Exchanges with a short segment repeat ARC/BLK moves. Exchanges of two long segments are
  new: about 5-10 % of chosen moves.
* **Endpoint tournament**: the free endpoint of the arc is the one, of two random agents, whose
  current outgoing (incoming) arc is weaker.
* **Dynamic lists**: nbSucc/nbPred are re-ranked at the current H every 2^20 ARC proposals. The
  eligibility filter is computed once (`nbOk`).
* costRepair maps rcn to ins, as it already does for arc.
* `AN_NORECON=1` turns all three off. It is bit-identical to 3e2f4bb in deterministic mode. That
  check needs `MERGED_HARD_WALL` raised on a loaded machine. `AN_RCNW=<w>` overrides the share.

## Differential tests (ANNEAL_SELFTEST=1)

New block `selftest-rcn`. For 20,000 random arcs, including endpoint and adjacent cuts, it builds
every exchange within the caps with the full evaluator and compares the set with `reconCands`. It
reports missing and false_legal. Then it checks the chosen move's C/G/E deltas, its legality and
C <= B, and the incremental state after the moves are applied.

The test ran on 7 generated instances (N=10..200) and on screen inputs at N=160/200/300/500. All of
missing, false_legal, move_mismatch and state_mismatch are 0, and the existing selftest lines stay
clean. The test caught one real bug during development, in R3 precedence, where the pred interval
must start at the earliest pred.

## Results (run.py, 4.4 s, pinned cores; compare.py, stratified bootstrap by input)

| comparison | inputs x seeds | mean delta / input [95 % CI] | x25 | W/T/L |
|---|---|---|---|---|
| screen: frozen (rcn+tournament+dyn) vs base | 35 x {default,1,2} | **+0.129 [+0.065, +0.206]** | +3.23 | 21/8/6 |
| screen: frozen vs base, default seed only | 35 x 1 | +0.115 [+0.061, +0.177] | +2.88 | 22/8/5 |
| screen: rcn alone vs base | 35 x 3 | +0.096 [+0.057, +0.138] | +2.40 | 21/8/6 |
| screen: frozen vs rcn alone | 35 x 3 | +0.033 [-0.000, +0.079] | +0.83 | 14/8/13 |
| dev: frozen vs base | 109 x {default,1} | **+0.106 [+0.079, +0.137]** | +2.64 | 62/30/17 |
| dev: frozen vs base, default seed only | 109 x 1 | +0.105 [+0.077, +0.137] | +2.63 | 60/30/19 |

Validity: no new failures. On screen, both sides have 0 invalid runs. On dev, base and frozen
fail on the same runs: unlockhard_n200_s2_ut, both seeds, "budget exceeded", which already fails on
3e2f4bb.

Dev families: stmt_collab +0.29, stmt_risk +0.25, rel_gain +0.20, rel_risk +0.17, it +0.13,
rel_mixed +0.12, stmt_cost +0.04, ut 0.00, rel_cost 0.00. The worst dev input is
local_risk_n500_s9_it at -0.11. Wall time p95 is 4.411 s and max 4.426 s, against
4.420 s for base. Peak RSS is 17.8 MB for both.

Frozen vs base on screen, by family:

| family | delta |
|---|---|
| stress_rand | +1.13 |
| stmt_risk | +0.30 |
| stress_zeroout | +0.26 |
| stmt_collab | +0.24 |
| adv_gain_risk_corr | +0.23 |
| rel_gain | +0.22 |
| rel_risk | +0.20 |
| rel_mixed | +0.10 |
| it | +0.08 |
| stmt_cost | +0.08 |
| ut | +0.01 |
| rel_cost | 0.00 |

Frozen and tight inputs are unchanged. The worst inputs are local_gain_n500_s5_it -0.12,
stmt_cost-n200-s1 -0.08 and stress_sparsegain_n300 -0.03.

Ablation at equal runtime: 12 dev plateau inputs (`tune_ids.tsv`), seeds default and 1, against an
`AN_NORECON=1` build carrying the same diag counters.

| variant | delta vs off |
|---|---|
| dynamic lists alone | +0.028 [-0.013, +0.072], 8/0/4 |
| rcn alone (default caps) | +0.189 (tune1), +0.199 (tune2) |
| rcn + tournament | +0.231 (vs rcn +0.031 [+0.006, +0.057]) |
| rcn + dynamic lists | +0.239 (vs rcn +0.040 [+0.000, +0.080]) |
| rcn, share 0.12 | +0.204 (vs rcn +0.015, n.s.) |
| rcn, cap 64 | +0.207 (vs rcn +0.018, n.s.) |
| rcn, wide gap 500 and R3 128 | +0.154 (vs rcn -0.036); lower throughput |
| rcn, narrow gap 64 and R3 32 | +0.162 (vs rcn -0.038) |
| rcn, 30 % random-y exploration | +0.181 (vs rcn -0.008) |

The losing knobs were removed. The frozen combination's lead over rcn alone is within noise on
screen: one input carries it, stress_rand_n500 at +0.76. It was positive on both independent sets.

Throughput: an rcn proposal costs about 200 ns, against about 100 ns for ins/blk/arc/rev (N=300-500,
final incumbent, `apply_prof.py`). Adaptation gives rcn a share of 0.13-0.30, or 0.05 on
interval-tight inputs. SA iterations per second drop by 10-25 % (`apply_diag_run.py` counters). The
quality gain nevertheless dominates.

Compact size: 54,889 characters, against 51,567 for the baseline, so +3,322.

## Reproduce

```bash
g++ -O2 -std=c++17 solver-merged/main.cpp -o wp2_frozen
cd /tmp/claude-0/s/497404932109/scratchpad/icpc910
python3 run.py --variant base=bin/base_3e2f4bb --variant new=/abs/wp2_frozen --manifest manifest.tsv \
  --split screen --seeds default,1,2 --out x.jsonl && python3 compare.py x.jsonl --a base --b new
SB_NOEXACT=1 ANNEAL_SELFTEST=1 MERGED_TL=0.3 ./wp2_frozen < input.in 2>&1 >/dev/null | grep selftest
```

Raw data: `/tmp/claude-0/s/497404932109/scratchpad/icpc910/wp2/`. It holds screen_rcn1.jsonl,
screen_final3.jsonl (variant d is rcn alone, dTdyn is the frozen build), tune1.jsonl, tune2.jsonl and
dev_frozen.jsonl.
