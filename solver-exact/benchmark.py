"""Run one reference scorer against the published examples and planted-feasible cases."""
import argparse
import math
from pathlib import Path
import random
import re
import statistics
import subprocess
import tempfile
import time


def planted(n, family, seed):
    rng = random.Random(seed)
    order = rng.sample(range(n), n)
    jobs = [(rng.randint(0, 100), rng.randint(0, 50000),
             rng.randint(1, 10000), rng.randint(1, 10000)) for _ in order]
    if family == "cost":
        order.sort(key=lambda x: jobs[x][1] / jobs[x][2] + rng.randrange(0, 6))
    context = 2000
    cost = 0
    for x in order:
        _, out, pin, pout = jobs[x]
        cost += pin * context + pout * out
        context += out
    budget = cost if family == "cost" else cost * (2 if family == "mixed" else 4)
    arcs = set(zip(order, order[1:]))
    windows = [None] * n
    for k, x in enumerate(order, 1):
        width = max(2, n // (8 if family in {"cost", "mixed"} else 2))
        windows[x] = (max(1, k - rng.randint(1, width)), min(n, k + rng.randint(1, width)))
    edges = [(x + 1, y + 1) for k, x in enumerate(order) for y in order[k + 1:]
             if rng.random() < min(0.035, 3 / n)]
    s, r = [], []
    for i in range(n):
        sg, rr = [], []
        for j in range(n):
            if i == j:
                g, e = 0, 0
            elif family == "risk":
                g, e = 40, (0 if (i, j) in arcs else rng.randint(0, 1000))
            elif family == "gain":
                g, e = (100 if (i, j) in arcs else rng.randint(0, 60)), 100
            else:
                g, e = rng.randint(0, 100), rng.randint(0, 1000)
            sg.append(str(g))
            rr.append(f"{e / 1000:.3f}")
        s.append(" ".join(sg))
        r.append(" ".join(rr))
    lines = [f"{n} 2000 {budget}"] + [" ".join(map(str, job)) for job in jobs]
    lines += s + r + [str(len(edges))] + [f"{x} {y}" for x, y in edges]
    lines += [f"{l} {h}" for l, h in windows]
    return ("\n".join(lines) + "\n").encode()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--readme", type=Path, required=True)
    parser.add_argument("--scorer", type=Path, required=True)
    parser.add_argument("--sizes", type=int, nargs="+", default=[40, 120, 250, 500])
    parser.add_argument("--timeout", type=float, default=5)
    parser.add_argument("--seed", type=int, default=521260)
    parser.add_argument("solvers", type=Path, nargs="+")
    args = parser.parse_args()
    cases = []
    for ix, sample in enumerate(re.findall(r"\*\*Input:\*\*\s*```text\n(.*?)```", args.readme.read_text(), re.S), 1):
        cases.append((f"sample-{ix}", sample.encode()))
    for k, fam in enumerate(["cost", "gain", "risk", "mixed"]):
        for n in args.sizes:
            cases.append((f"{fam}-{n}", planted(n, fam, args.seed + 100 * k + n)))
    stats = {s: [] for s in args.solvers}
    with tempfile.TemporaryDirectory() as temp:
        ip, op = Path(temp) / "input.txt", Path(temp) / "output.txt"
        for idx, (name, data) in enumerate(cases):
            ip.write_bytes(data)
            for solver in args.solvers[idx % len(args.solvers):] + args.solvers[:idx % len(args.solvers)]:
                start = time.monotonic()
                try:
                    run = subprocess.run([str(solver.resolve())], input=data, capture_output=True, timeout=args.timeout)
                    elapsed = time.monotonic() - start
                    op.write_bytes(run.stdout)
                    judged = subprocess.run([str(args.scorer.resolve()), str(ip), str(op)],
                                            capture_output=True, text=True, check=False)
                    valid = run.returncode == 0 and judged.returncode == 0
                    points = float(re.search(r"points: ([0-9.]+)", judged.stdout)[1]) if valid else 0
                except subprocess.TimeoutExpired:
                    elapsed, valid, points = time.monotonic() - start, False, 0
                if name.startswith("sample-"):
                    expected = [14.0714859355, 0.1836316438][int(name[-1])-1]
                    assert valid and math.isclose(points, expected, abs_tol=1e-10)
                stats[solver].append((name, valid, points, elapsed))
                print(f"{name:12} {solver.name:20} valid={int(valid)} points={points:13.10f} time={elapsed:.3f}s", flush=True)
        for solver, measurements in stats.items():
            generated = [m for m in measurements if not m[0].startswith("sample")]
            print(f"{solver.name}: {sum(m[1] for m in generated)}/{len(generated)} valid, "
                  f"points={sum(m[2] for m in generated):.6f}, "
                  f"median={statistics.median(m[3] for m in generated):.3f}s, max={max(m[3] for m in generated):.3f}s")


if __name__ == "__main__":
    main()
