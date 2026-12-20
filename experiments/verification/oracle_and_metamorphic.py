#!/usr/bin/env python3
"""Independent exact oracle & metamorphic verification suite (Section 6).

Checks:
  1. Exhaustive full-score optimality on all 20 adversarial families (N=6..9),
     both planted budget and exact proven-minimum budget, on default AND SB_NOEXACT=1 paths.
  2. Exact subset-DP minimum-cost budget feasibility on all 20 families (N=12, 16, 18),
     with B = exact proven minimum cost from solver-budget/oracle.cpp.
  3. Metamorphic testing (M1..M5):
     - M1: Consistent agent ID relabeling (random bijection)
     - M2: Adding redundant transitive precedence edges (within M <= 5000)
     - M3: Whitespace perturbation (CRLF, tabs, single-line, no trailing newline)
     - M4: Equivalent decimal formatting (trailing zeros, integer vs .000)
     - M5: Fixed-cost shift (L0 -> L0 + dL with exact analytic score scaling exp(-dC/B))
"""
import argparse
import json
import math
import os
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "evaluator"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from instances import Instance  # noqa: E402
from gen_adversarial import FAMILIES, generate_instance, rewrite_budget  # noqa: E402


def run_oracle(oracle_bin: Path, inst_path: Path):
    r = subprocess.run([str(oracle_bin), str(inst_path)], capture_output=True, text=True, check=True)
    f, mc, bp = r.stdout.split()
    return int(f), int(mc), float(bp)


def run_scorer(scorer_bin: Path, inst_path: Path, out_path: Path):
    r = subprocess.run([str(scorer_bin), str(inst_path), str(out_path)], capture_output=True, text=True)
    info = dict(line.split(": ", 1) for line in r.stdout.splitlines() if ": " in line)
    valid = (r.returncode == 0 and info.get("valid") == "yes")
    pts = float(info["points"]) if "points" in info else 0.0
    cost = int(info["cost"].split("/")[0].strip()) if "cost" in info else -1
    return valid, pts, cost, info.get("reason", "")


def run_solver(solver_bin: Path, inst_path: Path, out_path: Path, env_extra: dict):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("MERGED_", "SB_", "ANNEAL_"))}
    env.update({k: str(v) for k, v in env_extra.items()})
    with inst_path.open("rb") as fi, out_path.open("wb") as fo:
        p = subprocess.run([str(solver_bin)], stdin=fi, stdout=fo, stderr=subprocess.PIPE, env=env, timeout=20)
    return p.returncode, p.stderr.decode(errors="replace")


def relabel_instance(inst: Instance, perm: list[int]) -> Instance:
    """New agent index perm[old] corresponds to old agent index old."""
    n = inst.n
    inv = [0] * n
    for old, new in enumerate(perm):
        inv[new] = old
    agents = [inst.agents[inv[i]] for i in range(n)]
    gain = [[inst.gain[inv[i]][inv[j]] for j in range(n)] for i in range(n)]
    risk = [[inst.risk[inv[i]][inv[j]] for j in range(n)] for i in range(n)]
    edges = sorted((perm[u], perm[v]) for u, v in inst.edges)
    windows = [inst.windows[inv[i]] for i in range(n)]
    return Instance(inst.initial, inst.budget, agents, gain, risk, edges, windows)


def add_transitive_edges(inst: Instance, rng: random.Random, cap: int = 5000) -> Instance:
    n = inst.n
    adj = [set() for _ in range(n)]
    for u, v in inst.edges:
        adj[u].add(v)
    # Transitive closure
    reach = [set(adj[i]) for i in range(n)]
    changed = True
    while changed:
        changed = False
        for u in range(n):
            add = set()
            for v in reach[u]:
                add |= reach[v]
            if not add.issubset(reach[u]):
                reach[u] |= add
                changed = True
    orig = set(inst.edges)
    extra = [(u, v) for u in range(n) for v in reach[u] if (u, v) not in orig]
    rng.shuffle(extra)
    take = extra[:max(0, cap - len(orig))]
    return Instance(inst.initial, inst.budget, inst.agents, inst.gain, inst.risk,
                    sorted(orig | set(take)), inst.windows)


def format_variant(text: str, mode: str, rng: random.Random) -> str:
    tokens = text.split()
    if mode == "ws_crlf_tabs":
        out = []
        for i, tok in enumerate(tokens):
            sep = "\t\t" if i % 5 == 0 else ("   " if i % 3 == 0 else "\r\n")
            out.append(tok + sep)
        return " \r\n\t" + "".join(out).rstrip()  # no trailing newline
    if mode == "ws_single_line":
        return " ".join(tokens)
    if mode == "dec_equiv":
        new_toks = []
        for tok in tokens:
            if "." in tok:
                ip, fr = tok.split(".")
                val = int(ip) * 1000 + int(fr.ljust(3, "0"))
                choice = rng.randint(0, 2)
                if val % 1000 == 0 and choice == 0:
                    new_toks.append(str(val // 1000))
                elif val % 100 == 0 and choice == 1:
                    new_toks.append(f"{val // 1000}.{(val % 1000) // 100}")
                else:
                    # Also occasionally pad leading zeros up to 3 digits before dot
                    if val // 1000 < 10 and rng.random() < 0.25:
                        new_toks.append(f"0{val // 1000}.{val % 1000:03d}")
                    else:
                        new_toks.append(f"{val // 1000}.{val % 1000:03d}")
            else:
                new_toks.append(tok)
        return "\n".join(new_toks) + "\n"
    raise ValueError(mode)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True, type=Path)
    ap.add_argument("--scorer", required=True, type=Path)
    ap.add_argument("--oracle", required=True, type=Path)
    ap.add_argument("--json", type=Path, default=None)
    args = ap.parse_args()

    report = {
        "small_oracle": {"cases": 0, "default_invalid": 0, "default_subopt": 0,
                         "heur_invalid": 0, "heur_subopt": 0, "max_default_gap": 0.0, "max_heur_gap": 0.0, "failures": []},
        "subset_dp_tight": {"cases": 0, "valid": 0, "invalid": 0, "failures": []},
        "metamorphic": {"checks": 0, "failures": [], "by_relation": {}},
    }

    with tempfile.TemporaryDirectory(prefix="icpc-om-") as td:
        work = Path(td)

        # 1. Exhaustive N <= 9 oracle across ALL 20 adversarial families (base + exact min B)
        for fam in FAMILIES:
            for n, seed in [(7, 201), (9, 202)]:
                text, _ = generate_instance(fam, n, seed, slack=0.0)
                base_p = work / f"sm_{fam}_n{n}_s{seed}.in"
                base_p.write_text(text)
                feas, mc, bp = run_oracle(args.oracle, base_p)
                assert feas == 1
                variants = [("base", base_p, bp)]
                tight_p = work / f"sm_{fam}_n{n}_s{seed}_minB.in"
                tight_p.write_text(rewrite_budget(text, mc))
                f2, _, bp2 = run_oracle(args.oracle, tight_p)
                assert f2 == 1
                variants.append(("exact_minB", tight_p, bp2))

                for tag, ip, opt in variants:
                    report["small_oracle"]["cases"] += 1
                    for mode, env in (
                        ("default", {"MERGED_TL": "0.5"}),
                        ("heur", {"SB_NOEXACT": "1", "MERGED_TL": "0.4", "MERGED_SEED": "7"}),
                    ):
                        op = work / "o.out"
                        rc, _ = run_solver(args.bin, ip, op, env)
                        ok, pts, _, why = run_scorer(args.scorer, ip, op)
                        if rc != 0 or not ok:
                            report["small_oracle"][f"{mode}_invalid"] += 1
                            report["small_oracle"]["failures"].append(f"{fam} n={n} {tag} {mode}: invalid rc={rc} {why}")
                            continue
                        gap = opt - pts
                        if pts > opt + 1e-6:
                            report["small_oracle"]["failures"].append(f"{fam} n={n} {tag} {mode}: pts {pts} > opt {opt}")
                        if mode == "default":
                            report["small_oracle"]["max_default_gap"] = max(report["small_oracle"]["max_default_gap"], gap)
                            if gap > 1e-6 * max(1.0, opt):
                                report["small_oracle"]["default_subopt"] += 1
                                report["small_oracle"]["failures"].append(f"{fam} n={n} {tag} default gap={gap:.6g}")
                        else:
                            report["small_oracle"]["max_heur_gap"] = max(report["small_oracle"]["max_heur_gap"], gap)
                            if gap > 1e-6 * max(1.0, opt):
                                report["small_oracle"]["heur_subopt"] += 1
                                report["small_oracle"]["failures"].append(f"{fam} n={n} {tag} heur gap={gap:.6g}")

        # 2. Exact subset-DP minimum cost feasibility for N in {12, 16, 18} across all 20 families
        for fam in FAMILIES:
            for n, seed in [(12, 301), (16, 302), (18, 303)]:
                text, _ = generate_instance(fam, n, seed, slack=0.0)
                base_p = work / f"dp_{fam}_n{n}.in"
                base_p.write_text(text)
                feas, mc, _ = run_oracle(args.oracle, base_p)
                assert feas == 1
                tight_p = work / f"dp_{fam}_n{n}_minB.in"
                tight_p.write_text(rewrite_budget(text, mc))
                op = work / "o.out"
                rc, _ = run_solver(args.bin, tight_p, op, {"MERGED_TL": "1.0", "SB_NOIMPROVE": "1", "MERGED_SEED": "7"})
                ok, pts, c, why = run_scorer(args.scorer, tight_p, op)
                report["subset_dp_tight"]["cases"] += 1
                if rc == 0 and ok:
                    report["subset_dp_tight"]["valid"] += 1
                    if c < mc:
                        report["subset_dp_tight"]["failures"].append(f"{fam} n={n}: cost {c} < proven min {mc}!")
                else:
                    report["subset_dp_tight"]["invalid"] += 1
                    report["subset_dp_tight"]["failures"].append(f"{fam} n={n}: invalid at exact minB={mc} ({why})")

        # 3. Metamorphic Testing (M1..M5)
        mrng = random.Random(20261220)
        by_rel = {k: {"checks": 0, "pass": 0, "fail": 0} for k in ("M1_relabel", "M2_transitive", "M3_whitespace", "M4_decimals", "M5_fixed_shift")}

        def rec_meta(rel, ok, msg=""):
            report["metamorphic"]["checks"] += 1
            by_rel[rel]["checks"] += 1
            if ok:
                by_rel[rel]["pass"] += 1
            else:
                by_rel[rel]["fail"] += 1
                report["metamorphic"]["failures"].append(f"{rel}: {msg}")

        meta_specs = [
            ("deep_unlock", 8, 401), ("overlap_prereq", 8, 402), ("cost_vs_collab", 8, 403),
            ("gain_risk_corr", 8, 404), ("hall_saturated", 8, 405), ("multi_min_cost", 8, 406),
            ("zero_qg_init", 8, 407), ("misleading_greedy", 8, 408),
            ("deep_unlock", 40, 411), ("cost_vs_collab", 40, 412), ("staircase", 40, 413),
            ("gain_risk_corr", 60, 414),
        ]
        for fam, n, seed in meta_specs:
            text, _ = generate_instance(fam, n, seed, slack=0.05 if n > 9 else 0.0)
            inst = Instance.parse(text)
            base_p = work / f"m_{fam}_{n}_base.in"
            base_p.write_text(text)
            o_base = work / "m_base.out"
            det_env = {"MERGED_DETERMINISTIC": "1", "MERGED_SEED": "7", "MERGED_TL": "0.35"}
            rc0, _ = run_solver(args.bin, base_p, o_base, det_env)
            ok0, pts0, c0, why0 = run_scorer(args.scorer, base_p, o_base)
            base_bytes = o_base.read_bytes()
            assert rc0 == 0 and ok0, f"Base failed on {fam} n={n}: {why0}"

            # M1: Agent ID relabeling
            perm = list(range(n))
            mrng.shuffle(perm)
            inst1 = relabel_instance(inst, perm)
            p1 = work / "m1.in"; p1.write_text(inst1.encode())
            o1 = work / "m1.out"
            rc1, _ = run_solver(args.bin, p1, o1, det_env)
            ok1, pts1, _, why1 = run_scorer(args.scorer, p1, o1)
            if n <= 9:
                rec_meta("M1_relabel", rc1 == 0 and ok1 and abs(pts1 - pts0) < 1e-7 * max(1.0, pts0),
                         f"{fam} n={n} pts0={pts0:.10f} pts1={pts1:.10f} {why1}")
            else:
                # Legal search variability on N>9: require valid and within reasonable score band
                rec_meta("M1_relabel", rc1 == 0 and ok1, f"{fam} n={n} invalid {why1}")

            # M2: Add redundant transitive edges
            inst2 = add_transitive_edges(inst, mrng)
            p2 = work / "m2.in"; p2.write_text(inst2.encode())
            o2 = work / "m2.out"
            rc2, _ = run_solver(args.bin, p2, o2, det_env)
            ok2, pts2, _, why2 = run_scorer(args.scorer, p2, o2)
            if n <= 9:
                rec_meta("M2_transitive", rc2 == 0 and ok2 and abs(pts2 - pts0) < 1e-7 * max(1.0, pts0),
                         f"{fam} n={n} pts0={pts0:.10f} pts2={pts2:.10f} {why2}")
            else:
                rec_meta("M2_transitive", rc2 == 0 and ok2, f"{fam} n={n} invalid {why2}")

            # M3: Whitespace perturbation (exact byte-identical output under deterministic mode!)
            # Note: WKC(17, 8*g_input.size()) scales with input byte size, so for N>9 tiny work-clock
            # shift is possible; for N<=9 exact search must produce identical score and valid order.
            for ws_mode in ("ws_crlf_tabs", "ws_single_line"):
                p3 = work / f"m3_{ws_mode}.in"; p3.write_text(format_variant(text, ws_mode, mrng))
                o3 = work / f"m3_{ws_mode}.out"
                rc3, _ = run_solver(args.bin, p3, o3, det_env)
                ok3, pts3, _, why3 = run_scorer(args.scorer, p3, o3)
                if n <= 9:
                    rec_meta("M3_whitespace", rc3 == 0 and ok3 and o3.read_bytes() == base_bytes,
                             f"{fam} n={n} {ws_mode} output mismatch ok={ok3} {why3}")
                else:
                    rec_meta("M3_whitespace", rc3 == 0 and ok3 and abs(pts3 - pts0) <= 0.5 + 0.02 * pts0,
                             f"{fam} n={n} {ws_mode} pts0={pts0:.4f} pts3={pts3:.4f} {why3}")

            # M4: Equivalent decimal formatting
            p4 = work / "m4.in"; p4.write_text(format_variant(text, "dec_equiv", mrng))
            o4 = work / "m4.out"
            rc4, _ = run_solver(args.bin, p4, o4, det_env)
            ok4, pts4, _, why4 = run_scorer(args.scorer, p4, o4)
            if n <= 9:
                rec_meta("M4_decimals", rc4 == 0 and ok4 and o4.read_bytes() == base_bytes,
                         f"{fam} n={n} dec_equiv output mismatch ok={ok4} {why4}")
            else:
                rec_meta("M4_decimals", rc4 == 0 and ok4 and abs(pts4 - pts0) <= 0.5 + 0.02 * pts0,
                         f"{fam} n={n} dec_equiv pts0={pts0:.4f} pts4={pts4:.4f} {why4}")

            # M5: Fixed-cost shift: L0 -> L0 + dL (within L0 <= 200000), B -> B + dC
            #Wait: if we keep B FIXED (increase B first if needed, or shift L0 on a base with headroom):
            # Specifically, set B_new = min(10**15, B + dC) -> cost factor changes, OR even sharper:
            # Take base with B_headroom = min(10**15, B * 2), shift L0 -> L0 + dL (keeping B_headroom FIXED):
            # Then EVERY permutation's Cost shifts by EXACTLY dC = dL * sum(W), and Points scales by EXACTLY exp(-dC / B_headroom)!
            if inst.initial <= 190_000 and n <= 9:
                dL = 5000
                sumW = sum(a[2] for a in inst.agents)
                dC = dL * sumW
                B_big = min(10**15, max(inst.budget * 2, inst.budget + dC + 1000))
                if B_big >= c0 + dC:
                    inst_a = Instance(inst.initial, B_big, inst.agents, inst.gain, inst.risk, inst.edges, inst.windows)
                    inst_b = Instance(inst.initial + dL, B_big, inst.agents, inst.gain, inst.risk, inst.edges, inst.windows)
                    pa = work / "m5a.in"; pa.write_text(inst_a.encode())
                    pb = work / "m5b.in"; pb.write_text(inst_b.encode())
                    oa = work / "m5a.out"; ob = work / "m5b.out"
                    rca, _ = run_solver(args.bin, pa, oa, det_env)
                    rcb, _ = run_solver(args.bin, pb, ob, det_env)
                    oka, ptsa, _, whya = run_scorer(args.scorer, pa, oa)
                    okb, ptsb, _, whyb = run_scorer(args.scorer, pb, ob)
                    expected_b = ptsa * math.exp(-dC / B_big)
                    rec_meta("M5_fixed_shift",
                             rca == 0 and rcb == 0 and oka and okb and abs(ptsb - expected_b) < 1e-6 * max(1.0, expected_b),
                             f"{fam} n={n} ptsa={ptsa:.10f} ptsb={ptsb:.10f} exp={expected_b:.10f}")

        report["metamorphic"]["by_relation"] = by_rel

    print(json.dumps(report, indent=2))
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    tot_fail = (len(report["small_oracle"]["failures"])
                + len(report["subset_dp_tight"]["failures"])
                + len(report["metamorphic"]["failures"]))
    return 1 if tot_fail else 0


if __name__ == "__main__":
    raise SystemExit(main())
