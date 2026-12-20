#!/usr/bin/env python3
"""Check which first-feasible source each suite uses (verifying whether release/dev/holdout invoke repair)."""
import argparse
import json
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "evaluator"))
from benchmark import cases, parse_diagnostics  # noqa: E402


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True, type=Path)
    ap.add_argument("--suite", default="release")
    ap.add_argument("--tl", default="0.5")
    ap.add_argument("--json", type=Path, required=True)
    args = ap.parse_args()

    counts = Counter()
    max_ff = 0.0
    by_fam = {}
    with tempfile.TemporaryDirectory(prefix="icpc-src-") as td:
        work = Path(td)
        for name, fam, n_val, encoded in cases(args.suite):
            inp = work / "c.in"
            inp.write_text(encoded)
            env = {
                "PATH": "/usr/bin:/bin",
                "MERGED_LOG": "1",
                "SB_NOIMPROVE": "1",
                "MERGED_TL": args.tl,
            }
            with inp.open("rb") as fi:
                p = subprocess.run([str(args.bin)], stdin=fi, stdout=subprocess.DEVNULL,
                                   stderr=subprocess.PIPE, env=env, timeout=15)
            d = parse_diagnostics(p.stderr.decode(errors="replace")) or {}
            src = "exact" if d.get("exact") == 1 else d.get("src", "missing")
            ff = d.get("first_feasible_t")
            if ff is not None and ff > max_ff:
                max_ff = ff
            counts[src] += 1
            by_fam.setdefault(fam, Counter())[src] += 1

    res = {
        "suite": args.suite,
        "total_cases": sum(counts.values()),
        "first_feasible_source_counts": dict(counts),
        "by_family": {k: dict(v) for k, v in by_fam.items()},
        "max_first_feasible_t_s": round(max_ff, 4),
    }
    args.json.parent.mkdir(parents=True, exist_ok=True)
    args.json.write_text(json.dumps(res, indent=2) + "\n")
    print(json.dumps(res, indent=2))


if __name__ == "__main__":
    raise SystemExit(main())
