# Raw results

One row per (instance, seed) from `bench.py`, validated by the unmodified scorer. Instance paths
point into the corpus built by `../make_corpus.sh /tmp/af/corpus`. Labels: `base` = c34e471;
`final` = A2 + V4; `final2` = final + fixpoint fallback; `final3` = the committed solver; `fb` (in `trig16_fb.csv`) = final2;
anything else = an experimental variant named in REPORT.md.

| files | report section |
|---|---|
| `base_it.csv`, `final_it.csv`, `base_rest.csv`, `final_rest.csv` | 6.1 full corpus |
| `freshperm_base.csv`, `freshperm_final.csv` | 6.1 fresh and perm, seeds 2–3 |
| `tight_final2.csv`, `tight_final3.csv`, `ut_base23.csv` | 6.2 tight sets, 3 seeds (baseline ultratight seed 1 is in `base_rest.csv`) |
| `rel_base.csv`, `rel_final.csv`, `dense_base.csv`, `dense_final.csv` | 6.3 ordinary instances |
| `adv_base.csv`, `adv_final.csv`, `adv_final2.csv`, `cgbench_adv.txt`, `trig16_*.csv` | 6.4 adversarial suites and the fallback |
| `hard_ut_R2.csv`, `hard_ut_R20.csv`, `hard_ut_R21.csv`, `trig_rs_*.csv`, `trn_base.csv` | 6.5 restart rule |
| `tight_I1.csv` | 6.6 `FB_INCR` |
| `hard_A*.csv`, `cgbench1.txt` | 3 Experiment A |
| `hard_ut_B*.csv`, `hard_ut_WR.csv` | 4 Experiment B |
| `hard_ut_C*.csv`, `hard_ut_V*.csv`, `tight_A2.csv`, `tight_V*.csv` | 5 Experiments C and D |
| `cm_*.csv` | cost-minimisation probe (`costmin_probe.py`) |
| `checks_a.txt`, `detcheck.txt` | 7 correctness checks |
| `*.log` | runner logs |

CSVs written before `bench.py` recomputed the cost of invalid outputs (`base_it`, `base_rest`,
`final_it`, `final_rest` and the earlier experiment files) show −100 % excess for invalid runs.
In those files the `valid` column is authoritative.
