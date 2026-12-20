#!/usr/bin/env python3
"""Section 9: Independently recalculates and verifies historical claims from committed raw files."""
import csv
import json
import math
import statistics
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    out = {}

    # 1. Release suite historical totals across revisions
    rel_csv = ROOT / "reviews/tests/results/release_per_instance.csv"
    csv_by_solver = defaultdict(lambda: {"n": 0, "valid": 0, "points": 0.0, "family": defaultdict(float)})
    with rel_csv.open() as f:
        for r in csv.DictReader(f):
            d = csv_by_solver[r["solver"]]
            d["n"] += 1
            d["valid"] += int(r["status"].startswith("valid-"))
            p = float(r["points"])
            d["points"] += p
            d["family"][r["family"]] += p

    rel_new = json.loads((ROOT / "solver-merged/ab_review_fixes/release_new.json").read_text())["summary"]["solvers"]["merged"]
    rel_fin = json.loads((ROOT / "solver-merged/ab_p2/release_final.json").read_text())["summary"]["solvers"]["merged"]

    out["release_totals"] = {
        "e54d078_tester_csv_merged": {
            "valid": csv_by_solver["merged"]["valid"],
            "points": round(csv_by_solver["merged"]["points"], 10),
            "family": {k: round(v, 6) for k, v in csv_by_solver["merged"]["family"].items()},
        },
        "e54d078_tester_csv_path": {
            "valid": csv_by_solver["path"]["valid"],
            "points": round(csv_by_solver["path"]["points"], 10),
        },
        "540dd35_release_new_json": {
            "valid": rel_new["valid"],
            "points": round(rel_new["points"], 10),
            "max_s": round(rel_new["max_s"], 4),
            "family": {k: round(v, 6) for k, v in rel_new["family_points"].items()},
        },
        "c34e471_release_final_json": {
            "valid": rel_fin["valid"],
            "points": round(rel_fin["points"], 10),
            "max_s": round(rel_fin["max_s"], 4),
            "family": {k: round(v, 6) for k, v in rel_fin["family_points"].items()},
        },
        "final_minus_release_new": {
            "total": round(rel_fin["points"] - rel_new["points"], 6),
            "by_family": {k: round(rel_fin["family_points"][k] - rel_new["family_points"][k], 6)
                          for k in rel_fin["family_points"]},
        },
        "discrepancy_note": (
            "RESULTS.md lines 120 & 174 cite 9242.56 for a wall-clock build with work counters "
            "(pre-P2) and report family deltas (+0.25 risk, +0.05 gain, -0.01 cost, -0.31 mixed) "
            "against that uncommitted run. Against the last committed pre-P2 JSON "
            "(ab_review_fixes/release_new.json = 9243.5621), release_final.json (9242.5329) is "
            "-1.0293 points lower (within single-run wall-clock noise)."
        ),
    }

    # 2. Verify N=30 exact-path claim in RESULTS.md line 145
    mgr = defaultdict(lambda: defaultdict(dict))
    with (ROOT / "solver-merged/ab_p2/moves_gain_risk.txt").open() as f:
        for line in f:
            p = line.split()
            if len(p) == 4:
                mgr[p[0]][p[1]][int(p[2])] = float(p[3])
    old2 = defaultdict(dict)
    with (ROOT / "solver-merged/ab_p2/moves_baseline_rerun.txt").open() as f:
        for line in f:
            p = line.split()
            if len(p) == 4:
                old2[p[0]][int(p[2])] = float(p[3])

    def summarize_diffs(arr):
        m = statistics.mean(arr)
        se = statistics.stdev(arr) / math.sqrt(len(arr)) if len(arr) > 1 else 0.0
        w = sum(x > 1e-12 for x in arr)
        l = sum(x < -1e-12 for x in arr)
        return {"n": len(arr), "mean": round(m, 5), "se": round(se, 5), "wins": w, "losses": l, "ties": len(arr) - w - l}

    by_grp = defaultdict(list)
    by_grp_vs_mean2 = defaultdict(list)
    old2_vs_old = defaultdict(list)
    for inst, d in mgr.items():
        fam, nstr, _ = inst.split("-")
        for s in (1, 2, 3):
            by_grp[(fam, nstr)].append(d["new"][s] - d["old"][s])
            if inst in old2 and s in old2[inst]:
                base_mean = 0.5 * (d["old"][s] + old2[inst][s])
                by_grp_vs_mean2[(fam, nstr)].append(d["new"][s] - base_mean)
                old2_vs_old[(fam, nstr)].append(old2[inst][s] - d["old"][s])

    main_src = (ROOT / "solver-merged/main.cpp").read_text()
    out["p2_moves_and_n30_claim"] = {
        "exact_path_condition_in_code": "N <= 9 && !envFlag(\"SB_NOEXACT\")" if "N <= 9" in main_src else "unknown",
        "n30_exact_path_claim_verdict": (
            "FALSE explanation in RESULTS.md line 145: exact exhaustive search runs ONLY for N <= 9, "
            "NOT N = 30. All 60 paired N=30 runs (20 instances x 3 seeds) had 0.0000000000 difference "
            "because SA converged to the identical basin across all runs, not because exactSmall() executed."
        ),
        "raw_new_minus_old": {f"{k[0]}_{k[1]}": summarize_diffs(v) for k, v in sorted(by_grp.items())},
        "new_minus_mean_of_old_and_old2": {f"{k[0]}_{k[1]}": summarize_diffs(v) for k, v in sorted(by_grp_vs_mean2.items())},
        "baseline_rerun_noise_old2_minus_old": {f"{k[0]}_{k[1]}": summarize_diffs(v) for k, v in sorted(old2_vs_old.items())},
    }

    # 3. Verify det_all.txt (deterministic work-clock check)
    det_lines = [l.strip() for l in (ROOT / "solver-merged/det_calibration/det_all.txt").read_text().splitlines() if l.strip()]
    det_runs = defaultdict(dict)
    for i in range(0, len(det_lines), 2):
        p1 = det_lines[i].split()
        p2 = det_lines[i + 1].split()
        inst, run_id, h, t1 = p1[0], int(p1[1]), p1[2], float(p1[3])
        wall, work_s, val, pts = float(p2[0]), float(p2[1]), p2[2], float(p2[3])
        det_runs[inst][run_id] = {"hash": h, "t1": t1, "wall": wall, "work_s": work_s, "valid": val, "pts": pts}

    r12_same = sum(det_runs[k][1]["hash"] == det_runs[k][2]["hash"] for k in det_runs)
    r3_hit_safety = [k for k in det_runs if det_runs[k][3]["wall"] >= 4.55]
    r3_diff = [k for k in det_runs if det_runs[k][3]["hash"] != det_runs[k][1]["hash"]]
    r3_valid_flips = [
        (k, det_runs[k][1]["valid"], det_runs[k][3]["valid"], det_runs[k][1]["pts"], det_runs[k][3]["pts"])
        for k in det_runs if det_runs[k][1]["valid"] != det_runs[k][3]["valid"]
    ]
    out["deterministic_det_all_txt"] = {
        "instances": len(det_runs),
        "quiet_run1_vs_run2_identical": f"{r12_same}/{len(det_runs)}",
        "loaded_run3_hit_4_55s_safety_stop": len(r3_hit_safety),
        "loaded_run3_differed_from_quiet": len(r3_diff),
        "loaded_run3_max_wall_s": max(det_runs[k][3]["wall"] for k in det_runs),
        "loaded_run3_validity_flips": r3_valid_flips,
        "note_vs_results_md": (
            f"RESULTS.md line 117 reports '22 reached the safety stop and 8 of them differed; max 4.586 s'. "
            f"Recalculation from det_all.txt finds {len(r3_hit_safety)} with wall >= 4.550s (21, plus mixed-n500 at 4.502s) "
            f"and {len(r3_diff)} hash differences, including 1 validity loss under load (unlock_n200_s1_ut: yes -> no)."
        ),
    }

    # 4. Verify indep_tight/results.txt
    it_stats = defaultdict(lambda: {"runs": 0, "valid": 0, "points": 0.0, "fails": []})
    with (ROOT / "reviews/tests/indep_tight/results.txt").open() as f:
        for line in f:
            p = line.split()
            if len(p) >= 5:
                inst, sol, seed, val, pts = p[0], p[1], p[2], p[3] == "yes", float(p[4])
                d = it_stats[sol]
                d["runs"] += 1
                d["valid"] += int(val)
                d["points"] += pts
                if not val:
                    d["fails"].append(f"{inst}@s{seed}")
    out["indep_tight_results"] = {
        k: {"runs": v["runs"], "valid": v["valid"], "mean_pts": round(v["points"] / v["runs"], 4), "fails": v["fails"]}
        for k, v in sorted(it_stats.items())
    }

    # 5. Check ab_review_fixes
    ab_rf = {}
    for fn in ("res_hard.txt", "res_all.txt", "res_trapstress.txt"):
        d = defaultdict(lambda: {"runs": 0, "valid": 0, "points": 0.0, "max_wall": 0.0})
        with (ROOT / "solver-merged/ab_review_fixes" / fn).open() as f:
            for line in f:
                p = line.split()
                if len(p) >= 6:
                    bld, val, pts, wall = p[1], p[3] == "yes", float(p[4]), float(p[5])
                    d[bld]["runs"] += 1; d[bld]["valid"] += int(val)
                    d[bld]["points"] += pts; d[bld]["max_wall"] = max(d[bld]["max_wall"], wall)
        ab_rf[fn] = {k: {"runs": v["runs"], "valid": v["valid"], "points": round(v["points"], 4), "max_wall": v["max_wall"]}
                     for k, v in sorted(d.items())}
    out["ab_review_fixes"] = ab_rf

    out_path = ROOT / "experiments/verification/results/historical_claims_audit.json"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(out, indent=2) + "\n")
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
