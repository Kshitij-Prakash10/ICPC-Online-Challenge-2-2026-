#!/usr/bin/env python3
"""Single-command paired candidate evaluator & ranker for ICPC Challenge Problem A.

Evaluates any set of candidate .cpp sources (compiled identically with g++ -O2 -std=c++17)
or prebuilt executables sequentially with alternating execution order, paired seeds,
official local_scorer ground truth, phase diagnostics, validity transitions, and 95% CIs.

Example (future candidates):
  python3 experiments/verification/evaluate_candidates.py \
    --candidate main=solver-merged/main.cpp \
    --candidate feas=/path/to/feas.cpp \
    --candidate score=/path/to/score.cpp \
    --candidate combined=/path/to/combined.cpp \
    --stage screen --out-dir experiments/verification/results/eval_run
"""
import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BENCH = ROOT / "evaluator" / "benchmark.py"
REBUILD_IT = ROOT / "reviews" / "tests" / "make_indep_tight.py"
IT_TSV = ROOT / "reviews" / "tests" / "indep_tight" / "budgets.tsv"


def compile_if_cpp(label: str, spec_path: Path, build_dir: Path):
    spec_path = spec_path.expanduser().resolve()
    if spec_path.suffix in (".cpp", ".cc", ".cxx"):
        out_bin = build_dir / f"cand_{label}"
        cmd = ["g++", "-O2", "-std=c++17", "-Wall", "-Wextra", str(spec_path), "-o", str(out_bin)]
        print(f"[build] {label}: {' '.join(cmd)}", flush=True)
        subprocess.run(cmd, check=True)
        return out_bin, spec_path
    if not spec_path.is_file() or not os.access(spec_path, os.X_OK):
        raise SystemExit(f"Candidate {label} is neither a .cpp source nor an executable: {spec_path}")
    return spec_path, None


def run_suite(suite_name: str, suite_args: list[str], bins: dict, srcs: dict,
              out_json: Path, seeds: str, timeout: float, env_extra: list[str], det: bool):
    cmd = [
        sys.executable, str(BENCH), "run",
        *suite_args,
        "--timeout", str(timeout),
        "--alternate-order",
        "--log-diagnostics",
        "--quiet",
        "--json", str(out_json),
    ]
    if seeds:
        cmd += ["--seeds", seeds]
    if det:
        cmd.append("--deterministic")
    for e in env_extra:
        cmd += ["--env", e]
    for label, bpath in bins.items():
        cmd += ["--solver", f"{label}={bpath}"]
        if srcs.get(label) is not None:
            cmd += ["--source", f"{label}={srcs[label]}"]
    print(f"\n[suite] {suite_name} -> {out_json.name}", flush=True)
    subprocess.run(cmd, check=True)
    return json.loads(out_json.read_text())


def format_markdown(all_results: dict, labels: list[str]) -> str:
    lines = ["# Candidate Evaluation Summary", ""]
    # Overall aggregate across suites
    agg = {l: {"points": 0.0, "valid": 0, "cases": 0, "invalid": 0, "timeout": 0,
               "max_s": 0.0, "peak_kib": 0} for l in labels}
    for sname, data in all_results.items():
        sols = data["summary"]["solvers"]
        for l in labels:
            s = sols[l]
            agg[l]["points"] += s["points"]
            agg[l]["valid"] += s["valid"]
            agg[l]["cases"] += s["cases"]
            agg[l]["invalid"] += s["invalid"]
            agg[l]["timeout"] += s["timeout"]
            agg[l]["max_s"] = max(agg[l]["max_s"], s["max_s"] or 0.0)
            agg[l]["peak_kib"] = max(agg[l]["peak_kib"], s["peak_kib"] or 0)

    ranked = sorted(labels, key=lambda l: (agg[l]["valid"], agg[l]["points"]), reverse=True)
    lines.append("## Overall Ranking (Aggregated Across Evaluated Suites)")
    lines.append("")
    lines.append("| Rank | Candidate | Valid / Total | Invalid | Timeouts | Total Points | Mean Points | Max Wall (s) | Peak RSS (MiB) |")
    lines.append("|---:|---|---:|---:|---:|---:|---:|---:|---:|")
    for rank, l in enumerate(ranked, 1):
        a = agg[l]
        mean_p = a["points"] / max(1, a["cases"])
        lines.append(
            f"| {rank} | `{l}` | {a['valid']}/{a['cases']} | {a['invalid']} | {a['timeout']} "
            f"| {a['points']:.4f} | {mean_p:.4f} | {a['max_s']:.3f} | {a['peak_kib']/1024:.2f} |"
        )
    lines.append("")

    for sname, data in all_results.items():
        lines.append(f"## Suite: `{sname}`")
        lines.append("")
        lines.append("| Candidate | Valid | Valid-Zero | Invalid | Timeout | Total Points | Mean | p95 (s) | Max (s) | Peak RSS (MiB) |")
        lines.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
        for l in ranked:
            s = data["summary"]["solvers"][l]
            rss = f"{(s['peak_kib'] or 0)/1024:.2f}"
            lines.append(
                f"| `{l}` | {s['valid']}/{s['cases']} | {s['valid_zero']} | {s['invalid']} | {s['timeout']} "
                f"| {s['points']:.4f} | {s['mean_points']:.4f} | {s['p95_s']:.3f} | {s['max_s']:.3f} | {rss} |"
            )
        pw = data["summary"].get("pairwise", {})
        if pw:
            lines.append("")
            lines.append("### Paired Differences")
            lines.append("")
            lines.append("| Pair | Total Δ | Mean Δ ± SE | 95% CI | Median Δ | W / L / T | Valid + / − | Worst Regression |")
            lines.append("|---|---:|---:|---|---:|---:|---:|---|")
            for pair, p in pw.items():
                vt = p["validity_transitions"]
                wr = p["worst_regression"]
                wr_s = f"{wr['diff']:+.4f} ({wr['case']})" if wr["case"] else "0"
                lines.append(
                    f"| `{pair}` | {p['points']:+.4f} | {p['mean_diff']:+.4f} ± {p['se_diff']:.4f} "
                    f"| [{p['ci95_low']:+.4f}, {p['ci95_high']:+.4f}] | {p['median']:+.4f} "
                    f"| {p['wins']}/{p['losses']}/{p['ties']} | +{vt['gained_validity']} / -{vt['lost_validity']} | {wr_s} |"
                )
        lines.append("")
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--candidate", action="append", required=True, metavar="NAME=PATH_OR_CPP")
    ap.add_argument("--stage", choices=("quick", "screen", "full"), default="screen")
    ap.add_argument("--include-release", action="store_true", help="Also run the 200-case release suite")
    ap.add_argument("--seeds", default="1", help="Comma-separated seeds for non-smoke suites")
    ap.add_argument("--timeout", type=float, default=5.0)
    ap.add_argument("--tl", type=str, default=None, help="Optional MERGED_TL/SB_TIME override for screening")
    ap.add_argument("--deterministic", action="store_true")
    ap.add_argument("--out-dir", type=Path, required=True)
    args = ap.parse_args()

    args.out_dir.mkdir(parents=True, exist_ok=True)
    env_extra = []
    if args.tl is not None:
        env_extra += [f"MERGED_TL={args.tl}", f"SB_TIME={args.tl}", f"LOCAL_CUTOFF={args.tl}"]

    with tempfile.TemporaryDirectory(prefix="icpc-cand-") as td:
        work = Path(td)
        bins, srcs = {}, {}
        for spec in args.candidate:
            label, sep, pstr = spec.partition("=")
            if not sep or not label or not pstr or label in bins:
                raise SystemExit(f"Invalid --candidate {spec!r}; expected unique NAME=PATH")
            b, s = compile_if_cpp(label, Path(pstr), work)
            bins[label] = b
            srcs[label] = s

        # Materialize indep_tight (16 independently certified tight cases)
        it_dir = work / "indep_tight"
        subprocess.run([sys.executable, str(REBUILD_IT), "--rebuild", str(IT_TSV), str(it_dir)],
                       check=True, stdout=subprocess.DEVNULL)

        suite_plan = [
            ("smoke", ["--suite", "smoke"], ""),
            ("development", ["--suite", "development"], args.seeds),
            ("holdout", ["--suite", "holdout"], args.seeds),
        ]
        if args.stage in ("screen", "full"):
            suite_plan.append(("indep_tight", ["--cases-dir", str(it_dir)], args.seeds))
            suite_plan.append(("adv_tight", ["--suite", "adv-tight"], args.seeds))
        if args.stage == "full":
            suite_plan.append(("adv_fresh_n500", ["--suite", "adv-fresh"], args.seeds))
        if args.include_release:
            suite_plan.append(("release", ["--suite", "release"], ""))

        all_results = {}
        for sname, sargs, s_seeds in suite_plan:
            out_json = args.out_dir / f"{sname}.json"
            all_results[sname] = run_suite(
                sname, sargs, bins, srcs, out_json, s_seeds, args.timeout, env_extra, args.deterministic
            )

        summary_md = format_markdown(all_results, list(bins.keys()))
        (args.out_dir / "SUMMARY.md").write_text(summary_md)
        print("\n" + summary_md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
