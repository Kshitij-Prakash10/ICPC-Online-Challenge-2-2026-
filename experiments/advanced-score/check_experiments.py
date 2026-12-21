#!/usr/bin/env python3
"""Exercise optional score operators against the solver's independent evaluator."""
import argparse
from pathlib import Path
import os
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "evaluator"))
from instances import Instance
TESTS = (
    ("solver-anneal/gen.py", "collab", 30, 884),
    ("solver-anneal/gen.py", "risk", 60, 886),
    ("solver-anneal/gen.py", "mixed", 80, 888),
    ("solver-anneal/gen.py", "cost", 12, 890),
    ("reviews/tests/gen_stress.py", "sparsegain", 24, 892),
    ("reviews/tests/gen_stress.py", "ties", 36, 894),
)

def inputs():
    for source, family, n, seed in TESTS:
        data = subprocess.check_output([sys.executable, str(ROOT / source), family, str(n), str(seed)])
        yield f"{family} n={n} seed={seed}", data
    n = 6
    gain = [[0 if i <= j else 100_000 if i == j + 1 else 11_000 for j in range(n)] for i in range(n)]
    risk = [[0] * n for _ in range(n)]
    zero_start = Instance(1, 100, [(0, 0, 1, 1)] * n, gain, risk, [], [(1, n)] * n)
    yield "zero-quality EDF start", zero_start.encode().encode()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("solver", type=Path)
    parser.add_argument("scorer", type=Path)
    parser.add_argument("work", type=Path)
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    instance, output = args.work / "case.in", args.work / "case.out"
    env = dict(os.environ, ANNEAL_SELFTEST="1", SB_NOEXACT="1", MERGED_TL="0.12",
               ANNEAL_MOVE_INDEX="1", ANNEAL_ARC_SWAP="1",
               ANNEAL_POLISH_SECONDS="0.04", ANNEAL_POLISH_WINDOW="7")
    for label, data in inputs():
        instance.write_bytes(data)
        result = subprocess.run([args.solver.resolve()], input=data, env=env,
                                capture_output=True, timeout=15, check=True)
        output.write_bytes(result.stdout)
        diagnostics = result.stderr.decode()
        print(f"{label}\n{diagnostics.strip()}", flush=True)
        if ("delta_mismatch=0 false_illegal=0" not in diagnostics or
                "sweep selftest" not in diagnostics or
                re.search(r"\bmismatch=[1-9]|verification mismatch", diagnostics)):
            raise SystemExit(f"Move verification failed for {label}")
        score = subprocess.run([args.scorer.resolve(), instance, output],
                               capture_output=True, text=True, timeout=5, check=True)
        if "valid: yes" not in score.stdout:
            raise SystemExit(f"Invalid result on {label}: {score.stdout}")
        print(score.stdout.strip(), flush=True)


if __name__ == "__main__":
    main()
