#!/usr/bin/env python3
"""Judge compatible command-line runner for ICPC Challenge Problem A."""
import argparse
from collections import Counter, defaultdict
import json
import math
import os
from pathlib import Path
import signal
import statistics
import subprocess
import tempfile
from time import monotonic, sleep

from instances import Instance, fixtures, generate, oracle


ROOT = Path(__file__).resolve().parent
SUITES = ('smoke', 'development', 'holdout', 'release')


def build(source, output):
    subprocess.run(['g++', '-O2', '-std=c++17', '-Wall', '-Wextra', str(ROOT / source),
                    '-o', str(output)], check=True)


def score(scorer, case, output):
    try:
        result = subprocess.run([scorer, case, output], capture_output=True, text=True, timeout=5)
    except (OSError, subprocess.TimeoutExpired) as error:
        return 'infrastructure-error', 0.0, str(error)
    info = dict(line.split(': ', 1) for line in result.stdout.splitlines() if ': ' in line)
    if result.returncode == 0 and info.get('valid') == 'yes':
        points = float(info['points'])
        return ('valid-zero' if points == 0 else 'valid-positive'), points, ''
    if result.returncode == 1 and info.get('valid') == 'no':
        return 'invalid', 0.0, info['reason']
    return 'infrastructure-error', 0.0, result.stderr or result.stdout or f'Scorer exit {result.returncode}'


def trial(binary, scorer, measure, case, directory, timeout):
    output, errors, metadata = (directory / p for p in ('output', 'stderr', 'metadata'))
    metadata.unlink(missing_ok=True)
    started = monotonic()
    peak = None
    with case.open('rb') as source, output.open('wb') as destination, errors.open('wb') as diagnostic:
        try:
            command = [str(measure), str(binary), str(metadata)]
            with subprocess.Popen(command, stdin=source, stdout=destination, stderr=diagnostic,
                                  start_new_session=True) as child:
                try:
                    while child.poll() is None:
                        remaining = timeout - (monotonic() - started)
                        if remaining <= 0:
                            raise subprocess.TimeoutExpired(command, timeout)
                        sleep(min(0.002, remaining))
                    if child.returncode:
                        status, detail = 'infrastructure-error', f'Measurer exit {child.returncode}'
                    else:
                        code, peak = map(int, metadata.read_text().split())
                        status = 'completed' if code == 0 else 'crash'
                        detail = '' if status == 'completed' else f'Solver exit {code}'
                except subprocess.TimeoutExpired:
                    try:
                        os.killpg(child.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    child.wait()
                    status, detail = 'timeout', f'Exceeded {timeout:g} seconds'
        except (OSError, ValueError) as error:
            status, detail = 'infrastructure-error', str(error)
    elapsed = monotonic() - started
    points = 0.0
    if status == 'completed':
        if peak is not None and peak > 256 * 1024:
            status, detail = 'memory-limit', 'Measured RSS exceeded 256 MiB'
        else:
            status, points, detail = score(scorer, case, output)
    return dict(status=status, points=points, elapsed_s=elapsed, peak_kib=peak,
                detail=detail, stderr=errors.read_bytes()[:2048].decode(errors='replace'))


def cases(suite):
    if suite == 'smoke':
        for name, instance in fixtures():
            yield name, 'fixture', instance
        return
    manifest = json.loads((ROOT / 'seeds.json').read_text())
    for row in manifest[suite]:
        name = '{family}-n{n}-s{seed}'.format(**row)
        yield name, row['family'], generate(**row)


def summarize(rows):
    groups = defaultdict(list)
    for row in rows:
        groups[row['solver']].append(row)
    summary = {}
    for label, trials in groups.items():
        elapsed = sorted(row['elapsed_s'] for row in trials)
        peak = [row['peak_kib'] for row in trials if row['peak_kib'] is not None]
        family = defaultdict(float)
        for row in trials:
            family[row['family']] += row['points']
        valid = sum(row['status'].startswith('valid-') for row in trials)
        summary[label] = dict(points=sum(row['points'] for row in trials), valid=valid,
                              cases=len(trials), status=dict(Counter(row['status'] for row in trials)),
                              p95_s=elapsed[math.ceil(0.95 * len(elapsed)) - 1], max_s=elapsed[-1],
                              peak_kib=max(peak, default=None), family_points=dict(family))
    pairwise = {}
    for i, (label, first) in enumerate(groups.items()):
        for other, second in list(groups.items())[i + 1:]:
            assert [r['case'] for r in first] == [r['case'] for r in second]
            differences = [a['points'] - b['points'] for a, b in zip(first, second)]
            pairwise[f'{label} minus {other}'] = dict(points=sum(differences),
                                                     wins=sum(d > 1e-9 for d in differences),
                                                     losses=sum(d < -1e-9 for d in differences),
                                                     median=statistics.median(differences))
    return dict(solvers=summary, pairwise=pairwise)


def run(args, directory, scorer):
    binaries = {}
    if args.edf:
        binaries['edf'] = directory / 'edf'
        build('edf.cpp', binaries['edf'])
    for spec in args.solver:
        label, separator, path = spec.partition('=')
        if not separator or not label or not path or label in binaries:
            raise SystemExit(f'Expected a unique solver NAME=PATH, got {spec!r}')
        executable = Path(path).expanduser().resolve()
        if not os.access(executable, os.X_OK) or not executable.is_file():
            raise SystemExit(f'Solver is missing or is not executable: {executable}')
        binaries[label] = executable
    if not binaries:
        raise SystemExit('Use --edf and/or --solver NAME=PATH')
    measure = directory / 'measure'
    build('measure.cpp', measure)
    rows = []
    for name, family, instance in cases(args.suite):
        case = directory / 'case.in'
        case.write_text(instance.encode())
        for label, binary in binaries.items():
            row = trial(binary, scorer, measure, case, directory, args.timeout)
            row.update(case=name, family=family, n=instance.n, solver=label)
            rows.append(row)
            if not args.quiet:
                print(f'{name:24} {label:12} {row["status"]:20} {row["points"]:12.8f} '
                      f'{row["elapsed_s"]:.3f}s {row["detail"]}', flush=True)
    summary = summarize(rows)
    if args.json:
        Path(args.json).write_text(json.dumps(dict(suite=args.suite, timeout_s=args.timeout,
                                                  summary=summary, trials=rows), indent=2) + '\n')
    print(json.dumps(summary, indent=2))
    return int(any(row['status'] == 'infrastructure-error' for row in rows))


def self_test(directory, scorer):
    expectations = {
        'sample1': (14.0714859355, '2 1 3 4'),
        'sample2': (0.1836316438, '2 3 1'),
        'first-slot': (0, '1 2'),
        'zero-singleton': (100 / math.e, '1'),
        'directed-path': (100 / math.e, '3 2 1'),
    }
    output = directory / 'check.out'
    case = directory / 'check.in'
    for name, instance in fixtures():
        case.write_text(instance.encode())
        if instance.n <= 9:
            exact, points = oracle(instance)
            expected, witness = expectations[name]
            if name == 'directed-path':
                assert instance.points((2, 1, 0)) > instance.points((0, 1, 2))
            assert abs(points - expected) < 5.1e-11, (name, points, expected)
            proposal = [int(i) - 1 for i in witness.split()]
            assert abs(instance.points(proposal) - points) < 1e-12
        else:
            exact = tuple(range(instance.n))
            assert instance.cost(exact) == instance.budget == 63_625_000_000_000
            points = instance.points(exact)
        output.write_text(' '.join(str(i+1) for i in exact) + '\n')
        status, judge_points, detail = score(scorer, case, output)
        assert status.startswith('valid-') and abs(judge_points-points) < 5.1e-11, (name, detail)
        if name == 'first-slot':
            output.write_text('2 1\n')
            assert score(scorer, case, output)[2] == 'position interval violated'
        if name == 'maximum-cost':
            instance.budget -= 1
            case.write_text(instance.encode())
            assert score(scorer, case, output)[2] == 'token-cost budget exceeded'
        print(f'{name}: verified')
    measure = directory / 'measure'
    build('measure.cpp', measure)
    case.write_text(next(fixtures())[1].encode())
    for expected, body in [
        ('valid-positive', "printf '2 1 3 4\\n'"),
        ('invalid', "printf '2 1 3 4 extra\\n'"),
        ('crash', 'exit 1'),
        ('timeout', 'sleep 5'),
    ]:
        solver = directory / 'fixture-solver'
        solver.write_text(f'#!/bin/sh\n{body}\n')
        solver.chmod(0o700)
        result = trial(solver, scorer, measure, case, directory, 0.2 if expected == 'timeout' else 5)
        assert result['status'] == expected, result
        print(f'runner {expected}: verified')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subcommands = parser.add_subparsers(dest='command', required=True)
    subcommands.add_parser('self-test', help='Check pinned scorer against exhaustive oracle and boundary cases')
    exact = subcommands.add_parser('oracle', help='Solve an instance exactly for N <= 9')
    exact.add_argument('instance', type=Path)
    export = subcommands.add_parser('export', help='Materialize a suite as .in files')
    export.add_argument('suite', choices=SUITES)
    export.add_argument('directory', type=Path)
    runner = subcommands.add_parser('run', help='Run one or more executables against a fixed suite')
    runner.add_argument('--suite', choices=SUITES, default='smoke')
    runner.add_argument('--solver', action='append', default=[], metavar='NAME=PATH')
    runner.add_argument('--edf', action='store_true', help='Include the structural EDF baseline')
    runner.add_argument('--timeout', default=5, type=float)
    runner.add_argument('--json')
    runner.add_argument('--quiet', action='store_true')
    args = parser.parse_args()
    if args.command == 'oracle':
        order, points = oracle(Instance.parse(args.instance.read_text()))
        print(json.dumps(dict(order=[i+1 for i in order] if order is not None else None,
                              points=points if order is not None else None)))
        return int(order is None)
    if args.command == 'export':
        args.directory.mkdir(parents=True, exist_ok=True)
        for name, _, instance in cases(args.suite):
            (args.directory / f'{name}.in').write_text(instance.encode())
        return 0
    if args.command == 'run' and (args.timeout <= 0 or not math.isfinite(args.timeout)):
        parser.error('Timeout must be positive and finite')
    with tempfile.TemporaryDirectory(prefix='icpc-eval-') as temporary:
        directory = Path(temporary)
        scorer = directory / 'local_scorer'
        build('../files/local_scorer.cpp', scorer)
        return self_test(directory, scorer) if args.command == 'self-test' else run(args, directory, scorer)


if __name__ == '__main__':
    raise SystemExit(main())
