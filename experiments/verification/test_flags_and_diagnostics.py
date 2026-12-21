#!/usr/bin/env python3
"""Regression tests for environment flag combinations and diagnostic consistency.

Verifies solver stderr diagnostics (MERGED_LOG, FEASIBILITY FAILURE, feasible flag,
reported points) against the unmodified official reference scorer across combinations of:
  MERGED_NOFB, MERGED_LOG, SB_NOEXACT, SB_NOIMPROVE, MERGED_DETERMINISTIC, MERGED_SEED.
"""
import argparse
import itertools
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "evaluator"))
from instances import generate  # noqa: E402


LOG_RE = re.compile(
    r"MERGED n=(\d+) exact=(\d+) first_feasible_t=(\S+) src=(\S+) "
    r"fb_end=(\S+) an_start=(\S+) sa_start=(\S+) an_repair=(\d+) "
    r"feasible=(\d+) points=(\S+) end=(\S+) work_s=(\S+) det=(\d+)"
)


def run_scorer(scorer: Path, inst: Path, outp: Path):
    r = subprocess.run([str(scorer), str(inst), str(outp)], capture_output=True, text=True, check=False)
    info = dict(line.split(": ", 1) for line in r.stdout.splitlines() if ": " in line)
    valid = r.returncode == 0 and info.get("valid") == "yes"
    pts = float(info["points"]) if "points" in info else 0.0
    reason = info.get("reason", "")
    return valid, pts, reason, r.returncode


def run_solver(binary: Path, inst: Path, outp: Path, env_extra: dict, timeout: float = 10.0):
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("MERGED_", "SB_", "ANNEAL_"))}
    for k, v in env_extra.items():
        if v is not None:
            env[k] = str(v)
    with inst.open("rb") as fi, outp.open("wb") as fo:
        p = subprocess.run([str(binary)], stdin=fi, stdout=fo, stderr=subprocess.PIPE,
                           env=env, timeout=timeout)
    return p.returncode, p.stderr.decode(errors="replace")


def check_case(binary: Path, scorer: Path, inst: Path, name: str, env_extra: dict, work: Path):
    outp = work / "sol.out"
    rc, err = run_solver(binary, inst, outp, env_extra)
    valid, s_pts, reason, s_rc = run_scorer(scorer, inst, outp)
    errs = []
    if rc != 0:
        errs.append(f"solver rc={rc}")
    if s_rc not in (0, 1):
        errs.append(f"scorer infrastructure rc={s_rc}")

    has_fail_msg = "FEASIBILITY FAILURE" in err
    m = LOG_RE.search(err)
    log_enabled = str(env_extra.get("MERGED_LOG", "")) not in ("", "0", "None") and env_extra.get("MERGED_LOG") is not None

    if valid and has_fail_msg:
        errs.append("printed FEASIBILITY FAILURE despite scorer valid=yes")
    if not valid and not has_fail_msg:
        # N=1 infeasible would not print FEASIBILITY FAILURE (guaranteed feasible by statement),
        # but for N>=2 infeasible must report FEASIBILITY FAILURE.
        n = int(inst.read_text().split()[0])
        if n >= 2:
            errs.append(f"missing FEASIBILITY FAILURE despite scorer valid=no ({reason})")

    if log_enabled:
        if not m:
            errs.append(f"MERGED_LOG enabled but summary line missing; stderr={err!r}")
        else:
            d_n = int(m.group(1))
            d_exact = int(m.group(2))
            d_src = m.group(4)
            d_feas = int(m.group(9))
            d_pts = float(m.group(10))
            d_det = int(m.group(13))
            if bool(d_feas) != valid:
                errs.append(f"log feasible={d_feas} != scorer valid={valid} ({reason})")
            if valid:
                if abs(d_pts - s_pts) > 1e-7 * max(1.0, s_pts):
                    errs.append(f"log points={d_pts:.10f} != scorer points={s_pts:.10f}")
            else:
                if d_pts != -1.0:
                    errs.append(f"infeasible log points={d_pts} expected -1.0")
            nofb = str(env_extra.get("MERGED_NOFB", "")) not in ("", "0", "None") and env_extra.get("MERGED_NOFB") is not None
            noexact = str(env_extra.get("SB_NOEXACT", "")) not in ("", "0", "None") and env_extra.get("SB_NOEXACT") is not None
            det_req = str(env_extra.get("MERGED_DETERMINISTIC", "")) not in ("", "0", "None") and env_extra.get("MERGED_DETERMINISTIC") is not None
            if d_det != int(det_req):
                errs.append(f"log det={d_det} != expected {int(det_req)}")
            if d_n >= 2 and d_n <= 9 and nofb and d_exact != 0:
                errs.append(f"MERGED_NOFB=1 but exact={d_exact}")
            if d_n >= 2 and d_n <= 9 and noexact and d_exact != 0:
                errs.append(f"SB_NOEXACT=1 but exact={d_exact}")
            if d_n >= 2 and d_n <= 9 and (not nofb) and (not noexact) and valid and d_exact != 1:
                errs.append(f"expected exact=1 on small feasible N={d_n}, got exact={d_exact} src={d_src}")
            if d_n >= 2 and nofb and valid and d_src != "anneal":
                errs.append(f"MERGED_NOFB=1 valid run expected src=anneal, got src={d_src}")
    else:
        if m:
            errs.append(f"MERGED_LOG disabled but summary line emitted: {m.group(0)}")

    return dict(
        case=name,
        env=env_extra,
        valid=valid,
        scorer_points=s_pts,
        reason=reason,
        stdout_bytes=outp.read_bytes(),
        errors=errs,
    )


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True, type=Path)
    ap.add_argument("--scorer", required=True, type=Path)
    ap.add_argument("--baseline-bin", type=Path, default=None,
                    help="Optional unpatched binary to verify byte-identity in default deterministic mode")
    ap.add_argument("--json", type=Path, default=None)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory(prefix="icpc-diag-") as td:
        work = Path(td)
        # Prepare test instances
        mid40 = work / "dev_mixed_n40.in"
        mid40.write_text(generate("mixed", 40, 3102).encode())
        # Deliberately unsolvable-in-0.05s tight case (from reviews/tests)
        tight200 = ROOT / "reviews/tests/feasfail_rand_n200_s1_ut.in"

        cases = [
            ("sample1", ROOT / "evaluator/fixtures/sample1.in", "0.10"),
            ("sample2", ROOT / "evaluator/fixtures/sample2.in", "0.10"),
            ("edge_n1_q0", ROOT / "solver-budget/tests/edge_n1_q0.in", "0.10"),
            ("edge_n1_costeqB", ROOT / "solver-budget/tests/edge_n1_costeqB.in", "0.10"),
            ("edge_zero_qual", ROOT / "solver-budget/tests/edge_zero_quality_zero_output.in", "0.10"),
            ("dev_mixed_n40", mid40, "0.15"),
            ("feasfail_n200_short", tight200, "0.08"),
        ]

        results = []
        failures = []

        # 1. Full Cartesian matrix of flags on sample1 and sample2
        for cname, cpath, tl in cases[:2]:
            for nofb, logv, noexact, noimp, det, seed in itertools.product(
                [None, "0", "1"],
                [None, "0", "1"],
                [None, "0", "1"],
                [None, "1"],
                ["0", "1"],
                ["1", "7"],
            ):
                # Keep matrix focused but thorough (~72 combos per sample)
                if logv == "0" and seed == "7":
                    continue
                if noexact == "0" and seed == "7":
                    continue
                env = {
                    "MERGED_NOFB": nofb,
                    "MERGED_LOG": logv,
                    "SB_NOEXACT": noexact,
                    "SB_NOIMPROVE": noimp,
                    "MERGED_DETERMINISTIC": det,
                    "MERGED_SEED": seed,
                    "MERGED_TL": tl,
                }
                res = check_case(args.bin, args.scorer, cpath, cname, env, work)
                results.append({k: v for k, v in res.items() if k != "stdout_bytes"})
                if res["errors"]:
                    failures.append((cname, env, res["errors"]))

        # 2. All edge & larger cases across key modes
        key_envs = [
            {"MERGED_LOG": "1"},
            {"MERGED_NOFB": "1", "MERGED_LOG": "1"},
            {"MERGED_NOFB": "0", "MERGED_LOG": "1", "SB_NOEXACT": "0", "SB_NOIMPROVE": "0"},
            {"MERGED_NOFB": "1", "MERGED_LOG": "1", "SB_NOIMPROVE": "1", "MERGED_DETERMINISTIC": "1", "MERGED_SEED": "7"},
            {"SB_NOEXACT": "1", "MERGED_LOG": "1", "MERGED_DETERMINISTIC": "1", "MERGED_SEED": "42"},
            {"SB_NOIMPROVE": "1", "MERGED_LOG": "1", "MERGED_DETERMINISTIC": "1", "MERGED_SEED": "1"},
        ]
        for cname, cpath, tl in cases[2:]:
            for ke in key_envs:
                env = dict(ke, MERGED_TL=tl)
                res = check_case(args.bin, args.scorer, cpath, cname, env, work)
                results.append({k: v for k, v in res.items() if k != "stdout_bytes"})
                if res["errors"]:
                    failures.append((cname, env, res["errors"]))

        # 3. Deterministic replay check (same seed -> byte-identical stdout)
        replay_checks = 0
        for cname, cpath, tl in [("sample1", cases[0][1], "0.10"), ("dev_mixed_n40", mid40, "0.20")]:
            for nofb in (None, "1"):
                env = {"MERGED_DETERMINISTIC": "1", "MERGED_SEED": "17", "MERGED_TL": tl}
                if nofb:
                    env["MERGED_NOFB"] = nofb
                r1 = check_case(args.bin, args.scorer, cpath, cname, env, work)
                r2 = check_case(args.bin, args.scorer, cpath, cname, env, work)
                replay_checks += 1
                if r1["stdout_bytes"] != r2["stdout_bytes"]:
                    failures.append((cname, env, ["deterministic replay stdout mismatch"]))

        # 4. Optional baseline byte-identity in default deterministic mode (MERGED_NOFB unset)
        baseline_checks = 0
        if args.baseline_bin:
            for cname, cpath, tl in [
                ("sample1", cases[0][1], "0.15"),
                ("sample2", cases[1][1], "0.15"),
                ("dev_mixed_n40", mid40, "0.25"),
                ("asan_n100", ROOT / "reviews/tests/asan_slotdp_unlock_n100_s2_ut.in", "0.40"),
            ]:
                env = {"MERGED_DETERMINISTIC": "1", "MERGED_SEED": "7", "MERGED_TL": tl}
                rb = check_case(args.baseline_bin, args.scorer, cpath, cname, env, work)
                rf = check_case(args.bin, args.scorer, cpath, cname, env, work)
                baseline_checks += 1
                if rb["stdout_bytes"] != rf["stdout_bytes"]:
                    failures.append((cname, env, ["baseline vs fixed stdout differs in default mode"]))

        summary = dict(
            total_checks=len(results),
            replay_checks=replay_checks,
            baseline_identity_checks=baseline_checks,
            failures=len(failures),
        )
        print(json.dumps(summary, indent=2))
        for cname, env, errs in failures[:20]:
            print("FAIL:", cname, env, errs)
        if args.json:
            args.json.parent.mkdir(parents=True, exist_ok=True)
            args.json.write_text(json.dumps(dict(summary=summary, failures=failures, checks=results), indent=2) + "\n")
        return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
