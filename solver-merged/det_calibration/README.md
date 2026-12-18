# Work-clock calibration

Data behind the per-category weights (`DET_PS`, `DET_PS_N`) in `solver-merged/main.cpp`.

- `dump_fit3.txt`: `MERGED_WORKDUMP=1` lines from wall-clock runs of the instances in `calib_instances.txt`, at `MERGED_TL` 4.4 and 2.0. Columns: instance, TL, `WORKDUMP`, `end=` (real seconds), `n=`, then the 21 category counters in `enum` order.
- `dump_val3.txt`: the same for the held-out `valid_instances.txt` at 4.4 s.
- `fit_weights.py`: floors plus a non-negative least-squares fit on the calibration rows, then a scale so that the minimum predicted/real ratio is 0.97. Run it in this folder: it prints the ratios and the integer weights that `main.cpp` uses.
- `det_all.txt`: the determinism check (24 instances × 3 runs; the third run under load).

Instance paths are relative to the session scratch folders used for the review: `rel/` is `evaluator/benchmark.py export release`, `agent1/ut/` comes from `solver-budget/make_tight.py`, and `tester/stress/` and `tester/trap/` come from `reviews/tests/gen_stress.py` and `solver-anneal/gen.py`. The instance files themselves are not committed.

To recalibrate on another machine, collect fresh dumps with `MERGED_WORKDUMP=1` (in the default wall-clock mode), rerun `fit_weights.py`, and paste the printed `A` and `B` rows into `DET_PS` and `DET_PS_N`.
