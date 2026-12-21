#!/usr/bin/env python3
"""Judge compatible command-line runner for ICPC Challenge Problem A.

Preserves original CLI and frozen seeds.json manifest while adding:
  - independent tight-budget and adversarial suites (plus --cases-dir)
  - multi-seed and repeated runs (--seeds, --repeats)
  - alternating solver execution order (--alternate-order)
  - per-instance diagnostics & phase timing statistics (--log-diagnostics)
  - reproducibility manifests (git, compiler, binary/source/scorer hashes)
  - paired comparisons with validity transitions, per-family diffs, and 95% CIs.
"""
import argparse
from collections import Counter, defaultdict
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import random
import re
import signal
import statistics
import subprocess
import sys
import tempfile
from time import monotonic, sleep

from instances import Instance, fixtures, generate, oracle


ROOT = Path(__file__).resolve().parent
REPO_ROOT = ROOT.parent
SUITES = ('smoke', 'development', 'holdout', 'release', 'adv-small', 'adv-tight', 'adv-fresh')

MERGED_LOG_RE = re.compile(
    r'MERGED n=(\d+) exact=(\d+) first_feasible_t=(\S+) src=(\S+) '
    r'fb_end=(\S+) an_start=(\S+) sa_start=(\S+) an_repair=(\d+) '
    r'feasible=(\d+) points=(\S+) end=(\S+) work_s=(\S+) det=(\d+)'
)


def sha256_file(path: Path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def cmd_output(cmd, cwd=None):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, cwd=cwd, timeout=5)
        return r.stdout.strip() if r.returncode == 0 else ''
    except Exception:
        return ''


def build(source, output):
    subprocess.run(['g++', '-O2', '-std=c++17', '-Wall', '-Wextra', str(ROOT / source),
                    '-o', str(output)], check=True)


def parse_diagnostics(stderr_text: str):
    m = MERGED_LOG_RE.search(stderr_text)
    if not m:
        return None
    def fval(s):
        try:
            v = float(s)
            return v if math.isfinite(v) else None
        except ValueError:
            return None
    return {
        'n': int(m.group(1)),
        'exact': int(m.group(2)),
        'first_feasible_t': fval(m.group(3)),
        'src': m.group(4),
        'fb_end_s': fval(m.group(5)),
        'an_start_s': fval(m.group(6)),
        'sa_start_s': fval(m.group(7)),
        'an_repair_rounds': int(m.group(8)),
        'feasible': int(m.group(9)),
        'reported_points': fval(m.group(10)),
        'internal_end_s': fval(m.group(11)),
        'work_s': fval(m.group(12)),
        'det': int(m.group(13)),
        'feasibility_failure_msg': ('FEASIBILITY FAILURE' in stderr_text),
    }


def score(scorer, case, output):
    try:
        result = subprocess.run([str(scorer), str(case), str(output)], capture_output=True, text=True, timeout=15)
    except (OSError, subprocess.TimeoutExpired) as error:
        return 'infrastructure-error', 0.0, str(error), {}
    info = dict(line.split(': ', 1) for line in result.stdout.splitlines() if ': ' in line)
    if result.returncode == 0 and info.get('valid') == 'yes':
        points = float(info['points'])
        meta = {}
        if 'cost' in info and '/' in info['cost']:
            c_str, b_str = info['cost'].split('/', 1)
            meta['cost'] = int(c_str.strip())
            meta['budget'] = int(b_str.strip())
        if 'gain' in info:
            meta['gain'] = float(info['gain'])
        if 'risk' in info:
            meta['risk'] = float(info['risk'])
        return ('valid-zero' if points == 0 else 'valid-positive'), points, '', meta
    if result.returncode == 1 and info.get('valid') == 'no':
        return 'invalid', 0.0, info['reason'], {}
    return 'infrastructure-error', 0.0, result.stderr or result.stdout or f'Scorer exit {result.returncode}', {}


def trial(binary, scorer, measure, case, directory, timeout, env_extra=None):
    output, errors, metadata = (directory / p for p in ('output', 'stderr', 'metadata'))
    metadata.unlink(missing_ok=True)
    env = dict(os.environ)
    if env_extra:
        env.update(env_extra)
    started = monotonic()
    peak = None
    with case.open('rb') as source, output.open('wb') as destination, errors.open('wb') as diagnostic:
        try:
            command = [str(measure), str(binary), str(metadata)]
            with subprocess.Popen(command, stdin=source, stdout=destination, stderr=diagnostic,
                                  env=env, start_new_session=True) as child:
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
    score_meta = {}
    if status == 'completed':
        if peak is not None and peak > 256 * 1024:
            status, detail = 'memory-limit', 'Measured RSS exceeded 256 MiB'
        else:
            status, points, detail, score_meta = score(scorer, case, output)
    stderr_full = errors.read_bytes().decode(errors='replace')
    stderr_text = stderr_full[:2048]
    # The MERGED summary line is printed last, so parse the whole stream, not the stored excerpt.
    diag = parse_diagnostics(stderr_full)
    row = dict(status=status, points=points, elapsed_s=elapsed, peak_kib=peak,
               detail=detail, stderr=stderr_text)
    if score_meta:
        row['score_meta'] = score_meta
    if diag is not None:
        row['diagnostics'] = diag
    return row


def cases(suite, cases_dir=None):
    if cases_dir is not None:
        d = Path(cases_dir)
        for p in sorted(d.glob('*.in')):
            name = p.stem
            # Infer family from leading prefix before _n or -n
            m = re.match(r'^(?:adv_|stress_|local_)?([a-zA-Z0-9_]+?)[_-]n\d+', name)
            fam = m.group(1) if m else 'custom'
            text = p.read_text()
            n_val = int(text.split()[0])
            yield name, fam, n_val, text
        return
    if suite == 'smoke':
        for name, instance in fixtures():
            yield name, 'fixture', instance.n, instance.encode()
        return
    if suite in ('adv-small', 'adv-tight', 'adv-fresh'):
        verif_dir = REPO_ROOT / 'experiments' / 'verification'
        if str(verif_dir) not in sys.path:
            sys.path.insert(0, str(verif_dir))
        from gen_adversarial import FAMILIES, generate_instance  # noqa: E402
        if suite == 'adv-small':
            specs = [(fam, n, s) for fam in FAMILIES for n, s in ((8, 101), (14, 102))]
        elif suite == 'adv-tight':
            specs = [(fam, n, s) for fam in FAMILIES for n, s in ((100, 501), (300, 502))]
        else:
            specs = [(fam, 500, 901) for fam in FAMILIES]
        for fam, n_val, seed in specs:
            text, _ = generate_instance(fam, n_val, seed, slack=0.0)
            yield f'adv_{fam}_n{n_val}_s{seed}', fam, n_val, text
        return
    manifest = json.loads((ROOT / 'seeds.json').read_text())
    for row in manifest[suite]:
        name = '{family}-n{n}-s{seed}'.format(**row)
        inst = generate(**row)
        yield name, row['family'], inst.n, inst.encode()


def quantile(sorted_vals, q):
    if not sorted_vals:
        return None
    idx = max(0, min(len(sorted_vals) - 1, math.ceil(q * len(sorted_vals)) - 1))
    return sorted_vals[idx]


def paired_ci95(diffs):
    n = len(diffs)
    if n == 0:
        return None, None, None, None
    mean_d = statistics.mean(diffs)
    if n == 1:
        return mean_d, 0.0, mean_d, mean_d
    sd = statistics.stdev(diffs)
    se = sd / math.sqrt(n)
    # Normal-approx CI + deterministic bootstrap CI when n >= 5
    if n >= 5:
        brng = random.Random(2026)
        boots = sorted(
            sum(diffs[brng.randrange(n)] for _ in range(n)) / n
            for _ in range(2000)
        )
        return mean_d, se, boots[50], boots[1950]
    return mean_d, se, mean_d - 1.96 * se, mean_d + 1.96 * se


def summarize(rows):
    groups = defaultdict(list)
    for row in rows:
        groups[row['solver']].append(row)
    summary = {}
    for label, trials in groups.items():
        elapsed = sorted(row['elapsed_s'] for row in trials)
        peak = [row['peak_kib'] for row in trials if row['peak_kib'] is not None]
        family = defaultdict(float)
        family_valid = defaultdict(int)
        family_total = defaultdict(int)
        for row in trials:
            family[row['family']] += row['points']
            family_total[row['family']] += 1
            if row['status'].startswith('valid-'):
                family_valid[row['family']] += 1
        st_counts = Counter(row['status'] for row in trials)
        valid_pos = st_counts.get('valid-positive', 0)
        valid_zero = st_counts.get('valid-zero', 0)
        valid = valid_pos + valid_zero
        total_pts = sum(row['points'] for row in trials)

        # Phase timing statistics when diagnostics are available
        phase_stats = {}
        for field in ('first_feasible_t', 'fb_end_s', 'an_start_s', 'sa_start_s', 'work_s'):
            vals = sorted(
                r['diagnostics'][field]
                for r in trials
                if r.get('diagnostics') and r['diagnostics'].get(field) is not None and r['diagnostics'][field] >= 0
            )
            if vals:
                phase_stats[field] = {
                    'count': len(vals),
                    'p50': quantile(vals, 0.50),
                    'p95': quantile(vals, 0.95),
                    'max': vals[-1],
                }

        entry = dict(
            points=total_pts,
            mean_points=(total_pts / len(trials)) if trials else 0.0,
            valid=valid,
            valid_positive=valid_pos,
            valid_zero=valid_zero,
            invalid=st_counts.get('invalid', 0),
            timeout=st_counts.get('timeout', 0),
            crash=st_counts.get('crash', 0),
            memory_limit=st_counts.get('memory-limit', 0),
            infrastructure_error=st_counts.get('infrastructure-error', 0),
            cases=len(trials),
            status=dict(st_counts),
            p50_s=quantile(elapsed, 0.50),
            p90_s=quantile(elapsed, 0.90),
            p95_s=quantile(elapsed, 0.95),
            p99_s=quantile(elapsed, 0.99),
            max_s=elapsed[-1],
            peak_kib=max(peak, default=None),
            family_points=dict(family),
            family_valid={f: f'{family_valid[f]}/{family_total[f]}' for f in family_total},
        )
        if phase_stats:
            entry['phase_timing'] = phase_stats
        summary[label] = entry

    pairwise = {}
    labels = list(groups.keys())
    for i, label in enumerate(labels):
        first = groups[label]
        for other in labels[i + 1:]:
            second = groups[other]
            key_fn = lambda r: (r['case'], r.get('seed'), r.get('repeat', 0))
            assert [key_fn(r) for r in first] == [key_fn(r) for r in second]
            differences = [a['points'] - b['points'] for a, b in zip(first, second)]
            mean_d, se_d, ci_lo, ci_hi = paired_ci95(differences)
            fam_diffs = defaultdict(float)
            v2i, i2v = [], []
            both_v = both_i = 0
            worst_reg = (0.0, None)
            best_gain = (0.0, None)
            for a, b, d in zip(first, second, differences):
                fam_diffs[a['family']] += d
                av = a['status'].startswith('valid-')
                bv = b['status'].startswith('valid-')
                tag = f"{a['case']}" + (f"@s{a['seed']}" if a.get('seed') is not None else '')
                if av and bv:
                    both_v += 1
                elif not av and not bv:
                    both_i += 1
                elif av and not bv:
                    i2v.append(tag)
                else:
                    v2i.append(tag)
                if d < worst_reg[0]:
                    worst_reg = (d, tag)
                if d > best_gain[0]:
                    best_gain = (d, tag)
            wins = sum(d > 1e-9 for d in differences)
            losses = sum(d < -1e-9 for d in differences)
            ties = len(differences) - wins - losses
            pairwise[f'{label} minus {other}'] = dict(
                points=sum(differences),
                mean_diff=mean_d,
                se_diff=se_d,
                ci95_low=ci_lo,
                ci95_high=ci_hi,
                wins=wins,
                losses=losses,
                ties=ties,
                median=statistics.median(differences),
                worst_regression={'diff': worst_reg[0], 'case': worst_reg[1]},
                best_gain={'diff': best_gain[0], 'case': best_gain[1]},
                validity_transitions={
                    'both_valid': both_v,
                    'both_invalid': both_i,
                    'gained_validity': len(i2v),
                    'lost_validity': len(v2i),
                    'gained_cases': i2v[:20],
                    'lost_cases': v2i[:20],
                },
                per_family_diff=dict(fam_diffs),
            )
    return dict(solvers=summary, pairwise=pairwise)


def build_manifest(binaries, sources, args):
    solver_info = {}
    for label, path in binaries.items():
        entry = {'binary': str(path), 'binary_sha256': sha256_file(path)}
        if label in sources and sources[label].is_file():
            entry['source'] = str(sources[label])
            entry['source_sha256'] = sha256_file(sources[label])
        solver_info[label] = entry
    return {
        'timestamp_utc': datetime.now(timezone.utc).isoformat(),
        'git_commit': cmd_output(['git', 'rev-parse', 'HEAD'], cwd=REPO_ROOT),
        'git_branch': cmd_output(['git', 'rev-parse', '--abbrev-ref', 'HEAD'], cwd=REPO_ROOT),
        'git_dirty': bool(cmd_output(['git', 'status', '--porcelain'], cwd=REPO_ROOT)),
        'compiler': cmd_output(['g++', '--version']).splitlines()[0] if cmd_output(['g++', '--version']) else 'unknown',
        'python': platform.python_version(),
        'platform': platform.platform(),
        'cpu_count': os.cpu_count(),
        'local_scorer_sha256': sha256_file(REPO_ROOT / 'files' / 'local_scorer.cpp'),
        'seeds_json_sha256': sha256_file(ROOT / 'seeds.json'),
        'solvers': solver_info,
        'options': {
            'suite': args.suite if not args.cases_dir else f'dir:{args.cases_dir}',
            'timeout_s': args.timeout,
            'seeds': args.seeds,
            'repeats': args.repeats,
            'alternate_order': args.alternate_order,
            'deterministic': args.deterministic,
            'log_diagnostics': args.log_diagnostics,
            'env': args.env,
        },
    }


def run(args, directory, scorer):
    binaries = {}
    sources = {}
    if args.edf:
        binaries['edf'] = directory / 'edf'
        build('edf.cpp', binaries['edf'])
        sources['edf'] = ROOT / 'edf.cpp'
    for spec in args.solver:
        label, separator, path = spec.partition('=')
        if not separator or not label or not path or label in binaries:
            raise SystemExit(f'Expected a unique solver NAME=PATH, got {spec!r}')
        executable = Path(path).expanduser().resolve()
        if not os.access(executable, os.X_OK) or not executable.is_file():
            raise SystemExit(f'Solver is missing or is not executable: {executable}')
        binaries[label] = executable
    for spec in args.source:
        label, separator, path = spec.partition('=')
        if not separator or not label or not path:
            raise SystemExit(f'Expected NAME=PATH for --source, got {spec!r}')
        sources[label] = Path(path).expanduser().resolve()
    if not binaries:
        raise SystemExit('Use --edf and/or --solver NAME=PATH')

    base_env = {}
    if args.deterministic:
        base_env['MERGED_DETERMINISTIC'] = '1'
    if args.log_diagnostics:
        base_env['MERGED_LOG'] = '1'
    for spec in args.env:
        k, sep, v = spec.partition('=')
        if not sep or not k:
            raise SystemExit(f'Expected KEY=VAL for --env, got {spec!r}')
        base_env[k] = v

    seed_list = [int(x) for x in args.seeds.split(',') if x.strip()] if args.seeds else [None]
    measure = directory / 'measure'
    build('measure.cpp', measure)

    labels = list(binaries.keys())
    rows = []
    pair_idx = 0
    for name, family, n_val, encoded in cases(args.suite, args.cases_dir):
        case = directory / 'case.in'
        case.write_text(encoded)
        for seed in seed_list:
            for rep in range(args.repeats):
                order_labels = list(labels)
                if args.alternate_order and len(order_labels) > 1:
                    shift = pair_idx % len(order_labels)
                    order_labels = order_labels[shift:] + order_labels[:shift]
                pair_idx += 1
                run_env = dict(base_env)
                if seed is not None:
                    for key in ('MERGED_SEED', 'SB_SEED', 'ANNEAL_SEED'):
                        run_env[key] = str(seed)
                trial_by_label = {}
                for label in order_labels:
                    row = trial(binaries[label], scorer, measure, case, directory, args.timeout, run_env)
                    row.update(case=name, family=family, n=n_val, solver=label)
                    if seed is not None:
                        row['seed'] = seed
                    if args.repeats > 1:
                        row['repeat'] = rep
                    trial_by_label[label] = row
                    if not args.quiet:
                        s_tag = f' s={seed}' if seed is not None else ''
                        print(f'{name:28}{s_tag} {label:12} {row["status"]:20} {row["points"]:12.8f} '
                              f'{row["elapsed_s"]:.3f}s {row["detail"]}', flush=True)
                # Append in canonical label order so pairwise alignment stays deterministic
                for label in labels:
                    rows.append(trial_by_label[label])

    summary = summarize(rows)
    manifest = build_manifest(binaries, sources, args)
    if args.json:
        out_path = Path(args.json)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(dict(
            suite=args.suite if not args.cases_dir else f'dir:{args.cases_dir}',
            timeout_s=args.timeout,
            reproducibility=manifest,
            summary=summary,
            trials=rows,
        ), indent=2) + '\n')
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
        status, judge_points, detail, _ = score(scorer, case, output)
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
    runner.add_argument('--cases-dir', type=Path, default=None,
                        help='Run all .in files from a directory instead of a built-in suite')
    runner.add_argument('--solver', action='append', default=[], metavar='NAME=PATH')
    runner.add_argument('--source', action='append', default=[], metavar='NAME=PATH',
                        help='Optional source file path recorded in the reproducibility manifest')
    runner.add_argument('--edf', action='store_true', help='Include the structural EDF baseline')
    runner.add_argument('--timeout', default=5, type=float)
    runner.add_argument('--seeds', default='', help='Comma-separated RNG seeds (e.g. 1,2,3)')
    runner.add_argument('--repeats', default=1, type=int, help='Repeats per (case, seed)')
    runner.add_argument('--alternate-order', action='store_true',
                        help='Alternate solver execution order across trials')
    runner.add_argument('--deterministic', action='store_true',
                        help='Pass MERGED_DETERMINISTIC=1 to solvers')
    runner.add_argument('--log-diagnostics', action='store_true',
                        help='Pass MERGED_LOG=1 and collect phase timing diagnostics')
    runner.add_argument('--env', action='append', default=[], metavar='KEY=VAL',
                        help='Additional environment variable passed to solvers')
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
        for name, _, _, encoded in cases(args.suite):
            (args.directory / f'{name}.in').write_text(encoded)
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
