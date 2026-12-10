#!/usr/bin/env python3
"""Paired synthetic benchmark and small exhaustive/move checks for Agent 4."""
import argparse
import itertools
import math
from pathlib import Path
import random
import subprocess
import tempfile
import time


def generate(family, n, seed):
    rng = random.Random(seed)
    plant = rng.sample(range(n), n)
    q = [rng.randrange(20, 81) for _ in plant]
    output = [rng.randrange(50001) for _ in plant]
    price = [rng.randrange(1, 10001) for _ in plant]
    pin = 35
    edges = [(x, y) for k, x in enumerate(plant) for y in plant[k + 1:]
             if rng.random() < min(0.24, 6 / n)]
    windows = [(0, n - 1)] * n
    for k, x in enumerate(plant):
        if family in ("conflict", "tight") or rng.random() < 0.5:
            windows[x] = (max(0, k - rng.randrange(n // 3 + 1)),
                          min(n - 1, k + rng.randrange(n // 3 + 1)))
    gain = [[0 if i == j else rng.randrange(100001) for j in plant] for i in plant]
    risk = [[0 if i == j else rng.randrange(1001) for j in plant] for i in plant]
    if family == "risk":
        gain = [[0 if i == j else 50000 for j in plant] for i in plant]
    if family == "chain":
        risk = [[0] * n for _ in plant]
        for x, y in zip(plant, plant[1:]):
            gain[x][y] = 100000
    if family == "conflict":
        for x, y in zip(plant, plant[1:]):
            gain[x][y] = 100000
            risk[x][y] = 1000

    def cost(order):
        context, total = pin, 0
        for x in order:
            total += price[x] * context + output[x]
            context += output[x]
        return total

    budget = cost(plant) if family in ("tight", "conflict") else 10**15

    def score(order):
        where = {x: k for k, x in enumerate(order)}
        if any(not left <= where[x] <= right for x, (left, right) in enumerate(windows)):
            return -1
        if any(where[x] >= where[y] for x, y in edges):
            return -1
        c = cost(order)
        if c > budget:
            return -1
        g = sum(gain[x][y] for x, y in zip(order, order[1:])) / 1000
        e = sum(risk[x][y] for x, y in zip(order, order[1:])) / 1000
        return 100 * (sum(q) + g) / (sum(q) + 100 * (n - 1)) * math.exp(-c / budget - .002 * e)

    lines = [f"{n} {pin} {budget}"]
    lines.extend(f"{q[x]} {output[x]} {price[x]} 1" for x in range(n))
    for matrix in (gain, risk):
        lines.extend(" ".join(f"{v // 1000}.{v % 1000:03d}" for v in row) for row in matrix)
    lines.append(str(len(edges)))
    lines.extend(f"{x + 1} {y + 1}" for x, y in edges)
    lines.extend(f"{left + 1} {right + 1}" for left, right in windows)
    return ("\n".join(lines) + "\n").encode(), score


def run(binary, instance, directory, scorer):
    in_path, out_path = directory / "in", directory / "out"
    in_path.write_bytes(instance)
    start = time.monotonic()
    result = subprocess.run([binary], input=instance, capture_output=True, timeout=5, check=True)
    elapsed = time.monotonic() - start
    out_path.write_bytes(result.stdout)
    scored = subprocess.run([scorer, in_path, out_path], capture_output=True, text=True)
    score = float(scored.stdout.split("points: ")[-1])
    order = tuple(int(x) - 1 for x in result.stdout.split())
    return score, elapsed, order, scored.returncode == 0, result.stderr


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scorer", required=True)
    ap.add_argument("--directed", required=True)
    ap.add_argument("--baseline")
    ap.add_argument("--moves")
    options = ap.parse_args()
    with tempfile.TemporaryDirectory() as storage:
        directory = Path(storage)
        if options.moves:
            proposals = 0
            for seed in range(48):
                n = 4 + seed % 5
                instance, oracle = generate("tight", n, 386 + seed)
                best = max(oracle(p) for p in itertools.permutations(range(n)))
                score, _, order, valid, moves = run(options.moves, instance, directory, options.scorer)
                assert valid and abs(score - best) < 1e-8 and abs(oracle(order) - best) < 1e-8
                proposals += int(moves)
            print(f"Exact-score agreement on 48 instances, differential checks on {proposals} moves", flush=True)
        if options.baseline:
            for family in ("chain", "risk", "conflict", "tight", "mixed"):
                gain_total = 0
                for seed, n in enumerate((80, 180, 500)):
                    instance, _ = generate(family, n, 4200 + seed)
                    a = run(options.directed, instance, directory, options.scorer)
                    b = run(options.baseline, instance, directory, options.scorer)
                    gain_total += a[0] - b[0]
                    print(f"{family:9} {n:3} {a[0]:12.7f} {b[0]:12.7f} {a[1]:.3f} {b[1]:.3f} {a[3]} {b[3]}", flush=True)
                print(f"{family} total difference {gain_total:+.7f}", flush=True)


if __name__ == "__main__":
    main()
