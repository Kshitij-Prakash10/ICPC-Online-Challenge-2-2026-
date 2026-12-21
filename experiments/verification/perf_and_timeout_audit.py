#!/usr/bin/env python3
"""Section 7: Performance, phase-timing, peak-RSS, and CPU-contention timeout audit.

Measures:
  1. Parsing + structural preprocessing baseline (MERGED_TL=0) on worst-case N=500 inputs.
  2. Full 4.4s sequential runs with MERGED_LOG=1: first_feasible_t, fb_end, an_start,
     sa_start, repair time, final validation/teardown overhead, total process elapsed time,
     peak RSS (KiB), and timeout frequency against the 5.0s contest limit.
  3. Adversarial staircase-deadline + infeasible-budget timeout stress test (both wall-clock
     and deterministic work-clock modes).
  4. Separate CPU contention experiments (2x and 4x CPU oversubscription) isolated from
     quiet sequential measurements.
"""
import argparse
import json
import multiprocessing
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "evaluator"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from benchmark import build, parse_diagnostics, trial  # noqa: E402
from gen_adversarial import generate_instance, rewrite_budget  # noqa: E402
from instances import generate as ev_generate  # noqa: E402


def _busy_spin(stop_ev):
    x = 1.0001
    while not stop_ev.is_set():
        x = (x * 1.0000001) % 1e9


def run_batch(binary, scorer, measure, cases, work, timeout, env_extra, workers=0):
    procs = []
    stop_ev = multiprocessing.Event()
    if workers > 0:
        for _ in range(workers):
            p = multiprocessing.Process(target=_busy_spin, args=(stop_ev,))
            p.daemon = True
            p.start()
            procs.append(p)
        time.sleep(0.15)
    rows = []
    try:
        for name, path in cases:
            row = trial(binary, scorer, measure, path, work, timeout, env_extra=env_extra)
            diag = row.get("diagnostics") or {}
            internal_end = diag.get("internal_end_s")
            teardown_s = (row["elapsed_s"] - internal_end) if internal_end is not None else None
            rows.append({
                "case": name,
                "status": row["status"],
                "points": row["points"],
                "elapsed_s": round(row["elapsed_s"], 4),
                "peak_kib": row["peak_kib"],
                "teardown_overhead_s": round(teardown_s, 4) if teardown_s is not None else None,
                "diagnostics": diag,
                "detail": row["detail"],
            })
    finally:
        if procs:
            stop_ev.set()
            for p in procs:
                p.join(timeout=2)
                if p.is_alive():
                    p.terminate()
    return rows


def summarize_rows(rows):
    el = sorted(r["elapsed_s"] for r in rows)
    pk = [r["peak_kib"] for r in rows if r["peak_kib"] is not None]
    to = sum(r["status"] == "timeout" for r in rows)
    td = [r["teardown_overhead_s"] for r in rows if r["teardown_overhead_s"] is not None]
    return {
        "count": len(rows),
        "timeouts": to,
        "valid": sum(r["status"].startswith("valid-") for r in rows),
        "min_s": el[0] if el else None,
        "median_s": el[len(el) // 2] if el else None,
        "max_s": el[-1] if el else None,
        "margin_to_5s": round(5.0 - el[-1], 4) if el else None,
        "max_peak_kib": max(pk) if pk else None,
        "max_teardown_s": max(td) if td else None,
    }


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True, type=Path)
    ap.add_argument("--scorer", required=True, type=Path)
    ap.add_argument("--json", type=Path, required=True)
    args = ap.parse_args()

    ncpu = os.cpu_count() or 2
    with tempfile.TemporaryDirectory(prefix="icpc-perf-") as td:
        work = Path(td)
        measure = work / "measure"
        build("measure.cpp", measure)

        # Build worst-case N=500 performance & deadline-stress test cases
        specs = [
            ("max_int_params_n500", generate_instance("max_int_params", 500, 901)[0]),
            ("dense_closure_m5000_n500", generate_instance("dense_closure", 500, 901)[0]),
            ("staircase_n500", generate_instance("staircase", 500, 901)[0]),
            ("deep_unlock_n500", generate_instance("deep_unlock", 500, 901)[0]),
            ("misleading_greedy_n500", generate_instance("misleading_greedy", 500, 901)[0]),
            ("hall_saturated_n500", generate_instance("hall_saturated", 500, 901)[0]),
            ("release_mixed_n500", ev_generate("mixed", 500, 324005).encode()),
            ("release_risk_n500", ev_generate("risk", 500, 323005).encode()),
        ]
        # Adversarial infeasible-budget staircase (forces fb to exhaust TL-0.35s, then enters an::run!)
        stair_txt, stair_meta = generate_instance("staircase", 500, 777)
        stair_inf_txt = rewrite_budget(stair_txt, max(1, stair_meta["planted_cost"] // 2))
        specs.append(("staircase_infeasible_B_n500", stair_inf_txt))

        cases = []
        for name, txt in specs:
            p = work / f"{name}.in"
            p.write_text(txt)
            cases.append((name, p))

        # 1. Parse + setup time (MERGED_TL=0)
        tl0_rows = run_batch(args.bin, args.scorer, measure, cases, work, 5.0,
                             {"MERGED_TL": "0", "MERGED_LOG": "1"}, workers=0)

        # 2. Quiet sequential default wall-clock (4.4s cutoff)
        seq_wall_rows = run_batch(args.bin, args.scorer, measure, cases, work, 5.0,
                                  {"MERGED_LOG": "1", "MERGED_SEED": "7"}, workers=0)

        # 3. Quiet sequential deterministic work-clock (4.4s work budget, 4.55s safety stop)
        seq_det_rows = run_batch(args.bin, args.scorer, measure, cases, work, 5.0,
                                 {"MERGED_DETERMINISTIC": "1", "MERGED_LOG": "1", "MERGED_SEED": "7"}, workers=0)

        # 4. Contention test (separate): 2x and 4x CPU oversubscription on 4 hardest cases
        hard_cases = [c for c in cases if c[0] in (
            "dense_closure_m5000_n500", "staircase_n500",
            "staircase_infeasible_B_n500", "release_mixed_n500"
        )]
        load2x_wall = run_batch(args.bin, args.scorer, measure, hard_cases, work, 5.0,
                                {"MERGED_LOG": "1", "MERGED_SEED": "7"}, workers=2 * ncpu)
        load4x_wall = run_batch(args.bin, args.scorer, measure, hard_cases, work, 5.0,
                                {"MERGED_LOG": "1", "MERGED_SEED": "7"}, workers=4 * ncpu)
        load2x_det = run_batch(args.bin, args.scorer, measure, hard_cases, work, 5.0,
                               {"MERGED_DETERMINISTIC": "1", "MERGED_LOG": "1", "MERGED_SEED": "7"}, workers=2 * ncpu)

        report = {
            "cpu_count": ncpu,
            "tl0_parse_setup": {"summary": summarize_rows(tl0_rows), "rows": tl0_rows},
            "sequential_wall_4_4s": {"summary": summarize_rows(seq_wall_rows), "rows": seq_wall_rows},
            "sequential_det_4_4s": {"summary": summarize_rows(seq_det_rows), "rows": seq_det_rows},
            "contention_2x_wall": {"workers": 2 * ncpu, "summary": summarize_rows(load2x_wall), "rows": load2x_wall},
            "contention_4x_wall": {"workers": 4 * ncpu, "summary": summarize_rows(load4x_wall), "rows": load4x_wall},
            "contention_2x_det": {"workers": 2 * ncpu, "summary": summarize_rows(load2x_det), "rows": load2x_det},
        }
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps({k: v["summary"] for k, v in report.items() if isinstance(v, dict) and "summary" in v}, indent=2))


if __name__ == "__main__":
    main()
