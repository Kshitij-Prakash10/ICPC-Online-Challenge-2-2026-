#!/usr/bin/env python3
"""Benchmark score-search variants in paired, sequential runs."""
import argparse
from collections import defaultdict
from hashlib import sha256
import json
import math
import os
from pathlib import Path
import random
import statistics
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "evaluator"))
from benchmark import build, cases, trial  # noqa: E402
from instances import generate  # noqa: E402


def instance_specs(suite):
    if suite in ("smoke", "development", "holdout", "release"):
        for name, family, instance in cases(suite):
            yield name, family, instance.n, instance.encode()
        return

    families = ("gain", "risk", "mixed", "cost")
    sizes = (80, 160, 500)
    base_seed = 524300 if suite == "screen" else 683701
    for index, family in enumerate(families):
        for n in sizes:
            seed = base_seed + index * 1000 + n
            instance = generate(family, n, seed)
            yield f"{family}-n{n}-s{seed}", family, n, instance.encode()

    for index, (family, n) in enumerate((("riskgain", 500), ("sparsegain", 160),
                                         ("entangled", 160), ("rand", 500))):
        seed = base_seed + 7000 + index
        data = subprocess.check_output(
            [sys.executable, str(ROOT / "reviews/tests/gen_stress.py"),
             family, str(n), str(seed)], text=True)
        yield f"{family}-n{n}-s{seed}", family, n, data


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def summarize(rows, labels):
    lines = []
    reference = {(r["case"], r["seed"]): r["points"] for r in rows
                 if r["variant"] == labels[0]}
    for label in labels:
        trials = [r for r in rows if r["variant"] == label]
        if not trials:
            continue
        valid = sum(r["status"].startswith("valid-") for r in trials)
        points = sum(r["points"] for r in trials)
        times = sorted(r["elapsed_s"] for r in trials)
        peak = max((r["peak_kib"] or 0 for r in trials), default=0)
        lines.append(f"{label}: {points:.6f} points, {valid}/{len(trials)} valid, "
                     f"p95 {times[math.ceil(len(times)*0.95)-1]:.3f}s, "
                     f"max {times[-1]:.3f}s, RSS {peak} KiB")
        if label == labels[0]:
            continue
        deltas = defaultdict(list)
        by_family = defaultdict(list)
        for r in trials:
            d = r["points"] - reference[r["case"], r["seed"]]
            deltas[r["case"]].append(d)
            by_family[r["family"]].append(d)
        pair = [d for values in deltas.values() for d in values]
        worst = min((r["points"]-reference[r["case"], r["seed"]], r["case"], r["seed"])
                    for r in trials)
        rng = random.Random(202603)
        means = [statistics.mean(values) for values in deltas.values()]
        resamples = sorted(statistics.mean(rng.choices(means, k=len(means)))
                           for _ in range(2000))
        lines.append(f"  paired {sum(pair):+.6f} points, mean {statistics.mean(pair):+.6f}, "
                     f"{sum(d > 1e-9 for d in pair)} wins, "
                     f"{sum(d < -1e-9 for d in pair)} losses, "
                     f"worst {worst[0]:+.6f} ({worst[1]}, seed {worst[2]})")
        lines.append(f"  95% instance bootstrap for mean {resamples[50]:+.6f} "
                     f"to {resamples[1949]:+.6f}")
        lines.append("  mean by family " + ", ".join(
            f"{key} {statistics.mean(ds):+.4f}" for key, ds in by_family.items()))
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--suite", choices=("smoke", "development", "holdout",
                                           "release", "screen", "confirm"), required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--json", type=Path, required=True)
    parser.add_argument("--binary", action="append", required=True, metavar="LABEL=PATH")
    parser.add_argument("--variant", action="append", required=True, metavar="NAME:BINARY[:KEY=VALUE,...]")
    parser.add_argument("--seed", type=int, action="append")
    parser.add_argument("--cutoff", type=float)
    parser.add_argument("--match", action="append", help="Only run names starting with one of these prefixes")
    args = parser.parse_args()
    binaries = {key: Path(value).resolve(strict=True)
                for key, value in (s.split("=", 1) for s in args.binary)}
    variants = []
    for spec in args.variant:
        parts = spec.split(":", 2)
        env = dict(item.split("=", 1) for item in parts[2].split(",")) if len(parts) == 3 else {}
        variants.append((parts[0], binaries[parts[1]], env))
    labels = [v[0] for v in variants]
    if len(set(labels)) != len(labels):
        parser.error("Variant names must be unique")

    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    scorer, measure = work / "scorer", work / "measure"
    build("../files/local_scorer.cpp", scorer)
    build("measure.cpp", measure)
    one_case = work / "case.in"
    original_env = {key: value for key, value in os.environ.items()
                    if not key.startswith(("MERGED_", "SB_", "ANNEAL_"))}
    rows = []
    metadata = {
        "suite": args.suite, "cutoff_override_s": args.cutoff, "seeds": args.seed or [None],
        "checkout": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
        "compiler": subprocess.check_output(["g++", "--version"], text=True).splitlines()[0],
        "binaries": {key: digest(path) for key, path in binaries.items()},
        "variants": args.variant,
    }
    for case_index, (name, family, n, data) in enumerate(instance_specs(args.suite)):
        if args.match and not name.startswith(tuple(args.match)):
            continue
        one_case.write_text(data)
        for seed_index, seed in enumerate(args.seed or [None]):
            batch = variants if (case_index + seed_index) % 2 == 0 else variants[::-1]
            for label, binary, extra_env in batch:
                saved_env = dict(os.environ)
                os.environ.clear()
                os.environ.update(original_env)
                os.environ["MERGED_LOG"] = "1"
                if seed is not None:
                    os.environ["MERGED_SEED"] = str(seed)
                if args.cutoff is not None:
                    os.environ["MERGED_TL"] = str(args.cutoff)
                os.environ.update(extra_env)
                try:
                    row = trial(binary, scorer, measure, one_case, work, timeout=5)
                finally:
                    os.environ.clear()
                    os.environ.update(saved_env)
                if row["status"] == "infrastructure-error":
                    raise RuntimeError(f"{name} {label}: {row['detail']}")
                row.update(case=name, family=family, n=n, seed=seed, variant=label)
                rows.append(row)
                print(f"{name:30} {str(seed):6} {label:12} {row['status']:16} "
                      f"{row['points']:12.8f} {row['elapsed_s']:5.3f}s", flush=True)
            args.json.write_text(json.dumps(dict(metadata=metadata, trials=rows)) + "\n")
    for line in summarize(rows, labels):
        print(line)


if __name__ == "__main__":
    main()
