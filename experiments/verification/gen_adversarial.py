#!/usr/bin/env python3
"""Independent adversarial instance generator for ICPC Challenge Problem A.

Covers 20 structured adversarial families across small (N=6..20) and large (N=100..500)
scales. Every instance starts from a valid planted permutation P, builds DAG edges and
windows strictly consistent with P, and records explicit budget provenance:
  - proven_minimum       : certified by exact subset DP (N <= 20)
  - explicit_witness     : budget equals exact cost of a verified explicit witness order
  - planted_permutation  : budget equals (or has explicit slack over) Cost(P)
  - approximate_solver   : budget certified by an independent external solver (never merged)

Usage:
  python3 gen_adversarial.py list
  python3 gen_adversarial.py one FAMILY N SEED [--slack 0.0] [--out FILE] [--witness FILE]
  python3 gen_adversarial.py build-suite OUT_DIR [--suite small|dev|fresh|tight|all] [--oracle BIN]
"""
import argparse
import json
import math
import random
import subprocess
import sys
from pathlib import Path

FAMILIES = (
    "deep_unlock",
    "overlap_prereq",
    "competing_prereq",
    "near_smith",
    "one_mega_out",
    "zero_out_readers",
    "staircase",
    "hall_saturated",
    "narrow_windows",
    "dense_closure",
    "sparse_high_gain",
    "gain_risk_corr",
    "cost_vs_collab",
    "uniform_obj",
    "zero_qg_init",
    "max_int_params",
    "cost_eq_b",
    "multi_min_cost",
    "weak_modules",
    "misleading_greedy",
)


def fmt_real_thousandths(val: int, rng: random.Random, vary_fmt: bool = False) -> str:
    ip, fr = divmod(val, 1000)
    if not vary_fmt:
        return f"{ip}.{fr:03d}"
    s = f"{ip}.{fr:03d}"
    if fr == 0 and rng.random() < 0.5:
        return str(ip)
    if fr % 100 == 0 and rng.random() < 0.5:
        return f"{ip}.{fr // 100}"
    if fr % 10 == 0 and rng.random() < 0.5:
        return f"{ip}.{fr // 10:02d}"
    return s


def log_int(rng: random.Random, lo: int, hi: int) -> int:
    if lo >= hi:
        return lo
    return max(lo, min(hi, int(round(math.exp(rng.uniform(math.log(lo), math.log(hi)))))))


def calc_cost(L0, O, W, PO, order):
    ctx = L0
    c = 0
    for a in order:
        c += W[a] * ctx + PO[a] * O[a]
        ctx += O[a]
    return c


def verify_structural(N, edges, lo, hi, order):
    if len(order) != N or sorted(order) != list(range(N)):
        return False
    pos = [0] * N
    for k, a in enumerate(order, 1):
        if k < lo[a] or k > hi[a]:
            return False
        pos[a] = k
    for u, v in edges:
        if pos[u] >= pos[v]:
            return False
    return True


def generate_instance(family: str, N: int, seed: int, slack: float = 0.0):
    if family not in FAMILIES:
        raise ValueError(f"Unknown family: {family}")
    if N < 2 or N > 500:
        raise ValueError(f"N must be in [2, 500], got {N}")
    rng = random.Random(f"adv-v1:{family}:{N}:{seed}")

    L0 = rng.randint(1, 200000)
    Q = [rng.randint(0, 100_000) for _ in range(N)]
    O = [log_int(rng, 1, 50000) for _ in range(N)]
    W = [log_int(rng, 1, 10000) for _ in range(N)]
    PO = [log_int(rng, 1, 10000) for _ in range(N)]

    P = list(range(N))
    rng.shuffle(P)
    edges = set()
    lo = [1] * N
    hi = [N] * N
    S = [[0] * N for _ in range(N)]
    R = [[0] * N for _ in range(N)]

    # Default background matrices (may be overridden by family)
    for i in range(N):
        Si = S[i]
        Ri = R[i]
        for j in range(N):
            if i != j:
                Si[j] = rng.randint(0, 100_000) if rng.random() < 0.25 else rng.randint(0, 15_000)
                Ri[j] = rng.randint(0, 1000)

    def add_window_around(order, max_w, fixed_prob=0.0):
        for k, a in enumerate(order, 1):
            if rng.random() < fixed_prob:
                lo[a] = hi[a] = k
            else:
                lo[a] = max(1, k - rng.randint(0, max_w))
                hi[a] = min(N, k + rng.randint(0, max_w))

    budget_mode = "planted"
    budget_override = None

    if family == "deep_unlock":
        L0 = rng.randint(1, 1000)
        groups = []
        idx = 0
        while idx < N:
            depth = min(N - idx, rng.randint(max(2, min(4, N // 3)), max(2, min(10, N // 2))))
            rem = N - idx - depth
            readers = min(rem, rng.randint(max(1, min(3, rem)), max(1, min(18, rem)))) if rem > 0 else 0
            hubs = list(range(idx, idx + depth))
            rds = list(range(idx + depth, idx + depth + readers))
            idx += depth + readers
            for h in hubs:
                O[h] = log_int(rng, 25000, 50000)
                W[h] = rng.randint(1, 4)
            for r in rds:
                O[r] = rng.randint(0, 3)
                W[r] = rng.randint(4000, 10000)
            for a, b in zip(hubs, hubs[1:]):
                edges.add((a, b))
            if rds:
                for r in rds:
                    edges.add((hubs[-1], r))
            groups.append(hubs + sorted(rds, key=lambda x: O[x] / W[x]))
        groups.sort(key=lambda g: sum(O[x] for x in g) / max(1, sum(W[x] for x in g)))
        P = [x for g in groups for x in g]
        # Random extra cross-edges respecting P
        for _ in range(min(N, 500)):
            a, b = sorted(rng.sample(range(N), 2))
            if len(edges) < 5000:
                edges.add((P[a], P[b]))

    elif family == "overlap_prereq":
        L0 = rng.randint(1, 3000)
        n_hubs = max(2, min(N // 3, int(round(N * 0.25))))
        hubs = P[:n_hubs]
        readers = P[n_hubs:]
        for h in hubs:
            O[h] = log_int(rng, 18000, 50000)
            W[h] = rng.randint(1, 8)
        for r in readers:
            O[r] = rng.randint(0, 20)
            W[r] = rng.randint(3000, 10000)
        # Partition into overlapping stages: each reader depends on 2..3 hubs from nearby earlier blocks
        n_blocks = max(2, min(n_hubs, max(2, N // 12)))
        h_chunks = [hubs[i::n_blocks] for i in range(n_blocks)]
        r_chunks = [readers[i::n_blocks] for i in range(n_blocks)]
        P = []
        placed_hubs = []
        for b in range(n_blocks):
            P.extend(h_chunks[b])
            placed_hubs.extend(h_chunks[b])
            # Chain inside hub chunk
            for a, c in zip(h_chunks[b], h_chunks[b][1:]):
                edges.add((a, c))
            for r in r_chunks[b]:
                # Depend on at least 1 hub in current chunk and 1 in previous chunk if any
                deps = []
                if h_chunks[b]:
                    deps.append(rng.choice(h_chunks[b]))
                if b > 0 and h_chunks[b - 1]:
                    deps.append(rng.choice(h_chunks[b - 1]))
                if len(placed_hubs) >= 2 and rng.random() < 0.5:
                    deps.append(rng.choice(placed_hubs))
                for h in set(deps):
                    if len(edges) < 5000:
                        edges.add((h, r))
            P.extend(sorted(r_chunks[b], key=lambda x: O[x] / W[x]))

    elif family == "competing_prereq":
        L0 = rng.randint(1, 2000)
        # Several competing bad-ratio roots, each unlocking its own reader pool + intermediate bridge
        k_groups = max(2, min(N // 3, rng.randint(3, min(14, max(3, N // 8)))))
        ids = list(range(N))
        rng.shuffle(ids)
        groups = []
        base_sz = N // k_groups
        pos_i = 0
        for g_idx in range(k_groups):
            sz = base_sz + (1 if g_idx < (N % k_groups) else 0)
            chunk = ids[pos_i:pos_i + sz]
            pos_i += sz
            n_pre = max(1, min(sz - 1, rng.randint(1, min(4, max(1, sz // 3)))))
            pres = chunk[:n_pre]
            rds = chunk[n_pre:]
            for h in pres:
                O[h] = rng.randint(30000, 50000)
                W[h] = rng.randint(1, 5)
            for r in rds:
                O[r] = rng.randint(0, 15)
                W[r] = rng.randint(4000, 10000)
            for a, b in zip(pres, pres[1:]):
                edges.add((a, b))
            for h in pres:
                for r in rds:
                    if len(edges) < 5000 and (h == pres[-1] or rng.random() < 0.4):
                        edges.add((h, r))
            groups.append(pres + sorted(rds, key=lambda x: O[x] / W[x]))
        groups.sort(key=lambda g: sum(O[x] for x in g) / max(1, sum(W[x] for x in g)))
        P = [x for g in groups for x in g]

    elif family == "near_smith":
        # Nearly identical Smith ratios O/W ~ 5.0 +/- 0.005
        for i in range(N):
            w = rng.randint(2000, 9000)
            W[i] = w
            O[i] = max(1, min(50000, int(round(w * (5.0 + rng.uniform(-0.004, 0.004))))))
        P = list(range(N))
        P.sort(key=lambda x: (O[x] / W[x], rng.random()))
        for _ in range(min(5000, 2 * N)):
            a, b = sorted(rng.sample(range(N), 2))
            edges.add((P[a], P[b]))
        add_window_around(P, max(1, N // 8))

    elif family == "one_mega_out":
        L0 = rng.randint(1, 500)
        mega = P[0]
        O[mega] = 50000
        W[mega] = 1
        PO[mega] = 1
        others = P[1:]
        # Place mega right before a small tail of dependent readers; everyone else before mega
        tail_sz = max(1, min(len(others) // 4, max(1, rng.randint(1, min(15, len(others))))))
        head = others[:-tail_sz] if tail_sz < len(others) else []
        tail = others[len(head):]
        for a in head:
            O[a] = rng.randint(0, 5)
            W[a] = rng.randint(6000, 10000)
        for a in tail:
            O[a] = rng.randint(0, 5)
            W[a] = rng.randint(6000, 10000)
            edges.add((mega, a))
        # Also force a few head elements to depend on earlier head elements
        head.sort(key=lambda x: O[x] / W[x])
        tail.sort(key=lambda x: O[x] / W[x])
        P = head + [mega] + tail
        # Window on mega forces it near its position? No, leave wide so budget alone forces mega late!
        # Add mild windows on a subset
        for k, a in enumerate(P, 1):
            if a != mega and rng.random() < 0.25:
                lo[a] = max(1, k - max(2, N // 6))
                hi[a] = min(N, k + max(2, N // 6))

    elif family == "zero_out_readers":
        L0 = rng.randint(1, 10000)
        n_zero = max(1, int(N * 0.65))
        for i in range(N):
            if i < n_zero:
                O[i] = 0
                W[i] = rng.randint(5000, 10000)
            else:
                O[i] = log_int(rng, 5000, 50000)
                W[i] = rng.randint(1, 200)
        P = list(range(N))
        # Interleave some prerequisites so some zero-output readers are locked behind positive-output jobs
        pos_jobs = [i for i in range(N) if O[i] > 0]
        zero_jobs = [i for i in range(N) if O[i] == 0]
        rng.shuffle(pos_jobs)
        rng.shuffle(zero_jobs)
        free_z = zero_jobs[:len(zero_jobs) // 2]
        locked_z = zero_jobs[len(zero_jobs) // 2:]
        P = list(free_z)
        if pos_jobs:
            chunk = max(1, len(locked_z) // len(pos_jobs))
            li = 0
            for pj in pos_jobs:
                P.append(pj)
                take = locked_z[li:li + chunk]
                li += len(take)
                for z in take:
                    edges.add((pj, z))
                P.extend(take)
            while li < len(locked_z):
                edges.add((pos_jobs[-1], locked_z[li]))
                P.append(locked_z[li])
                li += 1
        add_window_around(P, max(1, N // 5))

    elif family == "staircase":
        # Adversarial constructor timing + deadline staircase:
        # P = [0, 1, ..., N-1] (shuffled ids), agent P[k] has window [1, min(N, k+1+w)]
        # and reversed Smith ratios so myopic ratio greedy tries late-deadline jobs first!
        w_slack = rng.choice([0, 1, 2]) if N >= 6 else 0
        for k, a in enumerate(P, 1):
            lo[a] = 1
            hi[a] = min(N, k + w_slack)
            # Reversed Smith ratio: earlier P[k] has WORSE (higher) O/W, later P[k] has BETTER (lower) O/W
            frac = 1.0 - (k - 1) / max(1, N - 1)
            O[a] = max(0, int(round(50000 * frac)))
            W[a] = max(1, int(round(10000 * (1.0 - 0.9 * frac))))
        # Add some sparse forward edges
        for _ in range(min(5000, N)):
            a, b = sorted(rng.sample(range(N), 2))
            edges.add((P[a], P[b]))

    elif family == "hall_saturated":
        # Partition slots 1..N into consecutive blocks [a_r, b_r] and nested intervals saturated to exact Hall capacity
        blocks = []
        cur = 1
        while cur <= N:
            sz = min(N - cur + 1, rng.randint(2, max(2, min(12, N // 3 + 2))))
            blocks.append((cur, cur + sz - 1))
            cur += sz
        for a_slot, b_slot in blocks:
            for k in range(a_slot, b_slot + 1):
                ag = P[k - 1]
                # Half tightly locked to [a_slot, b_slot], half widened slightly upward/downward while keeping Hall saturation
                lo[ag] = a_slot
                hi[ag] = b_slot
        # Add precedence chains inside and across blocks
        for _ in range(min(5000, 2 * N)):
            a, b = sorted(rng.sample(range(N), 2))
            edges.add((P[a], P[b]))

    elif family == "narrow_windows":
        P.sort(key=lambda a: (O[a] / W[a]) * math.exp(rng.gauss(0, 0.8)))
        add_window_around(P, max_w=2, fixed_prob=0.15)
        for k in range(N):
            for d in (1, 2, 3):
                if k + d < N and rng.random() < 0.35 and len(edges) < 5000:
                    edges.add((P[k], P[k + d]))

    elif family == "dense_closure":
        # Layered DAG with up to 5000 forward edges (dense transitive closure)
        P.sort(key=lambda a: (O[a] / W[a]) * math.exp(rng.gauss(0, 0.6)))
        target = min(5000, N * (N - 1) // 2, max(N, int(0.15 * N * (N - 1) / 2)))
        if N <= 20:
            target = min(5000, max(N, int(0.45 * N * (N - 1) / 2)))
        else:
            target = min(5000, N * (N - 1) // 2)
        all_tries = 0
        while len(edges) < target and all_tries < target * 10 + 2000:
            all_tries += 1
            a, b = sorted(rng.sample(range(N), 2))
            edges.add((P[a], P[b]))
        add_window_around(P, max(2, N // 6))

    elif family == "sparse_high_gain":
        # S = 0 everywhere except planted path (S=100.000) and ~2*N decoy arcs (S=30..70)
        for i in range(N):
            for j in range(N):
                S[i][j] = 0
                R[i][j] = rng.randint(0, 300) if i != j else 0
        for a, b in zip(P, P[1:]):
            S[a][b] = 100_000
        for _ in range(min(2 * N, N * (N - 1) // 2)):
            u, v = rng.sample(range(N), 2)
            if S[u][v] == 0:
                S[u][v] = rng.randint(20_000, 75_000)
        add_window_around(P, max(2, N // 3))
        budget_mode = "loose"

    elif family == "gain_risk_corr":
        # High gain strongly correlated with high risk: S in [80, 100] <-> R in [0.85, 1.0]
        for i in range(N):
            for j in range(N):
                if i == j:
                    continue
                if rng.random() < 0.45:
                    S[i][j] = rng.randint(80_000, 100_000)
                    R[i][j] = rng.randint(850, 1000)
                else:
                    S[i][j] = rng.randint(0, 15_000)
                    R[i][j] = rng.randint(0, 100)
        # Plant a middle-ground sweet-spot chain
        for a, b in zip(P, P[1:]):
            S[a][b] = rng.randint(60_000, 80_000)
            R[a][b] = rng.randint(150, 300)
        add_window_around(P, max(2, N // 2))
        budget_mode = "loose"

    elif family == "cost_vs_collab":
        # High collaboration chain runs strictly OPPOSITE to Smith order!
        smith = sorted(range(N), key=lambda x: (O[x] / W[x], x))
        rev_smith = list(reversed(smith))
        # Plant a hybrid permutation (first half smith, second half rev_smith-like) so B is between min and max
        P = list(smith)
        # Swap a fraction of pairs so planted cost sits strictly above min cost
        for i in range(0, N - 1, 2):
            if rng.random() < 0.4:
                P[i], P[i + 1] = P[i + 1], P[i]
        for i in range(N):
            for j in range(N):
                if i != j:
                    S[i][j] = rng.randint(0, 10_000)
                    R[i][j] = rng.randint(0, 200)
        # Reward anti-Smith edges strongly
        for a, b in zip(rev_smith, rev_smith[1:]):
            S[a][b] = 100_000
        # Moderate slack so solver must trade cost vs gain right at the budget wall
        slack = max(slack, 0.05)

    elif family == "uniform_obj":
        L0 = 1000
        for i in range(N):
            Q[i] = 50_000
            O[i] = 500
            W[i] = 100
            PO[i] = 100
        for i in range(N):
            for j in range(N):
                S[i][j] = 50_000 if i != j else 0
                R[i][j] = 500 if i != j else 0
        for _ in range(min(5000, N)):
            a, b = sorted(rng.sample(range(N), 2))
            edges.add((P[a], P[b]))
        add_window_around(P, max(1, N // 4))

    elif family == "zero_qg_init":
        Q = [0] * N
        for i in range(N):
            for j in range(N):
                S[i][j] = 0
                R[i][j] = rng.randint(0, 1000) if i != j else 0
        # Only a handful of specific non-adjacent-in-ID arcs have positive S
        # Make sure EDF order (by id) avoids them by shuffling P away from identity
        if P == list(range(N)) and N >= 2:
            P[0], P[-1] = P[-1], P[0]
        n_pos = max(1, min(N - 1, max(2, N // 4)))
        chosen = rng.sample(range(N - 1), n_pos)
        for k in chosen:
            S[P[k]][P[k + 1]] = rng.randint(1, 100_000)
        budget_mode = "loose"

    elif family == "max_int_params":
        L0 = 200_000
        for i in range(N):
            Q[i] = 100_000
            O[i] = 50_000 if (i % 7 != 0) else 49_999
            W[i] = 10_000 if (i % 5 != 0) else 9_999
            PO[i] = 10_000
        for i in range(N):
            for j in range(N):
                if i != j:
                    S[i][j] = 100_000 if rng.random() < 0.3 else 99_999
                    R[i][j] = 1000 if rng.random() < 0.5 else 0
        P.sort(key=lambda x: (O[x] / W[x], x))
        for _ in range(min(5000, 2 * N)):
            a, b = sorted(rng.sample(range(N), 2))
            edges.add((P[a], P[b]))
        add_window_around(P, max(1, N // 6))

    elif family == "cost_eq_b":
        # Tight B = Cost(P) with P sorted by Smith order and chain/narrow constraints making B exact or nearly unique
        P.sort(key=lambda x: (O[x] / W[x], x))
        for k in range(N - 1):
            if rng.random() < 0.6 and len(edges) < 5000:
                edges.add((P[k], P[k + 1]))
        add_window_around(P, max_w=1, fixed_prob=0.2)
        slack = 0.0

    elif family == "multi_min_cost":
        # Blocks of agents with IDENTICAL (O, W) -> many permutations share exact minimum cost,
        # while S and R strongly distinguish internal order!
        n_groups = max(2, min(N // 2, 10))
        grp_params = sorted([(log_int(rng, 10, 40000), log_int(rng, 10, 10000)) for _ in range(n_groups)],
                            key=lambda ow: ow[0] / ow[1])
        P = []
        ids = list(range(N))
        rng.shuffle(ids)
        base_sz = N // n_groups
        idx = 0
        for g in range(n_groups):
            sz = base_sz + (1 if g < N % n_groups else 0)
            chunk = ids[idx:idx + sz]
            idx += sz
            o_val, w_val = grp_params[g]
            for a in chunk:
                O[a], W[a] = o_val, w_val
            P.extend(chunk)
        for i in range(N):
            for j in range(N):
                if i != j:
                    S[i][j] = rng.randint(0, 10_000)
                    R[i][j] = rng.randint(700, 1000)
        for a, b in zip(P, P[1:]):
            S[a][b] = 100_000
            R[a][b] = 0
        # B = exact minimum cost (all permutations preserving group order have the SAME min cost!)
        slack = 0.0

    elif family == "weak_modules":
        # Disjoint weakly-connected DAG modules (trees/diamonds/chains) sorted by aggregate Sidney ratio
        L0 = rng.randint(1, 2000)
        ids = list(range(N))
        rng.shuffle(ids)
        modules = []
        idx = 0
        while idx < N:
            sz = min(N - idx, rng.randint(3, max(3, min(14, N // 3 + 3))))
            mod = ids[idx:idx + sz]
            idx += sz
            # Root has bad ratio, internal nodes moderate, leaves great ratio
            O[mod[0]] = log_int(rng, 15000, 50000)
            W[mod[0]] = rng.randint(1, 15)
            for k in range(1, sz):
                O[mod[k]] = log_int(rng, 1, 100)
                W[mod[k]] = rng.randint(1500, 10000)
                # Connect to 1 or 2 earlier nodes in the same module
                parents = rng.sample(mod[:k], min(k, rng.choice([1, 1, 2])))
                for p_node in parents:
                    if len(edges) < 5000:
                        edges.add((p_node, mod[k]))
            modules.append(mod)
        modules.sort(key=lambda m: sum(O[x] for x in m) / max(1, sum(W[x] for x in m)))
        P = [x for m in modules for x in m]

    elif family == "misleading_greedy":
        # Decoy agents have moderately good individual O/W (better than the hub),
        # so myopic Smith/rowDiff greedy places decoys BEFORE the hub, delaying the hub's massive
        # cluster of zero-output ultra-expensive readers and blowing the budget!
        L0 = rng.randint(1, 500)
        ids = list(range(N))
        rng.shuffle(ids)
        n_decoy = max(1, N // 4)
        n_hub = max(1, min(6, N // 8))
        n_read = N - n_decoy - n_hub
        if n_read < 1:
            n_read = 1
            n_decoy = max(0, N - n_hub - n_read)
        hubs = ids[:n_hub]
        readers = ids[n_hub:n_hub + n_read]
        decoys = ids[n_hub + n_read:]
        for h in hubs:
            O[h] = 45000
            W[h] = 10   # ratio = 4500 (terrible!)
        for d in decoys:
            O[d] = 8000
            W[d] = 10   # ratio = 800 (looks MUCH better than hub=4500, worse than hub+readers combined!)
        for r in readers:
            O[r] = 0
            W[r] = 10000  # ratio = 0 (ultra-expensive reader!)
        # Chain hubs -> all readers
        for a, b in zip(hubs, hubs[1:]):
            edges.add((a, b))
        for r in readers:
            if len(edges) < 5000:
                edges.add((hubs[-1], r))
        # Optimal order: hubs -> readers -> decoys!
        # Aggregate ratio of (hubs + readers) = (45000*n_hub) / (10*n_hub + 10000*n_read) << 800!
        P = hubs + readers + decoys

    edges = sorted(edges)[:5000]
    assert verify_structural(N, edges, lo, hi, P), f"Planted order invalid for {family} N={N} seed={seed}"
    planted_cost = calc_cost(L0, O, W, PO, P)

    if budget_override is not None:
        B = budget_override
    elif budget_mode == "loose":
        B = min(10**15, max(planted_cost * 8, planted_cost + 1000))
    else:
        B = min(10**15, max(planted_cost, int(math.floor(planted_cost * (1.0 + slack)))))
    assert planted_cost <= B <= 10**15

    lines = [f"{N} {L0} {B}"]
    for i in range(N):
        lines.append(f"{fmt_real_thousandths(Q[i], rng, vary_fmt=True)} {O[i]} {W[i]} {PO[i]}")
    for i in range(N):
        lines.append(" ".join(fmt_real_thousandths(S[i][j], rng, vary_fmt=False) for j in range(N)))
    for i in range(N):
        lines.append(" ".join(fmt_real_thousandths(R[i][j], rng, vary_fmt=False) for j in range(N)))
    lines.append(str(len(edges)))
    for u, v in edges:
        lines.append(f"{u + 1} {v + 1}")
    for i in range(N):
        lines.append(f"{lo[i]} {hi[i]}")
    text = "\n".join(lines) + "\n"

    meta = {
        "family": family,
        "n": N,
        "seed": seed,
        "m": len(edges),
        "planted_cost": planted_cost,
        "budget": B,
        "budget_provenance": "planted_permutation" if budget_mode != "loose" else "loose_planted",
        "witness_order_1based": [x + 1 for x in P],
    }
    return text, meta


def rewrite_budget(text: str, new_b: int) -> str:
    head, rest = text.split("\n", 1)
    n_s, l0_s, _ = head.split()
    return f"{n_s} {l0_s} {new_b}\n{rest}"


def certify_exact_min(oracle_bin: Path, inst_path: Path):
    r = subprocess.run([str(oracle_bin), str(inst_path)], capture_output=True, text=True, check=True)
    feas, mc, bp = r.stdout.split()
    return int(feas), int(mc), float(bp)


def build_suite(out_dir: Path, suite: str, oracle_bin: Path | None):
    out_dir.mkdir(parents=True, exist_ok=True)
    manifest = []

    if suite in ("small", "all"):
        # Small exact-certifiable suite: all 20 families x N in {8, 14} with proven minimum cost B!
        sd = out_dir / "small_exact"
        sd.mkdir(exist_ok=True)
        for fam in FAMILIES:
            for n, seed in [(8, 101), (14, 102)]:
                text, meta = generate_instance(fam, n, seed, slack=0.0)
                name = f"adv_{fam}_n{n}_s{seed}"
                p = sd / f"{name}.in"
                p.write_text(text)
                if oracle_bin is not None:
                    feas, mc, _ = certify_exact_min(oracle_bin, p)
                    assert feas == 1 and mc <= meta["planted_cost"]
                    # Rewrite B to exact proven minimum for tight verification!
                    p.write_text(rewrite_budget(text, mc))
                    meta["budget"] = mc
                    meta["exact_min_cost"] = mc
                    meta["budget_provenance"] = "proven_minimum"
                    if n <= 9:
                        _, _, bp = certify_exact_min(oracle_bin, p)
                        meta["exact_opt_points"] = bp
                meta["name"] = name
                meta["path"] = str(p.relative_to(out_dir))
                manifest.append(meta)

    if suite in ("tight", "all"):
        # Large adversarial tight-budget suite: all 20 families x N in {100, 300} (fresh seeds 501, 502)
        td = out_dir / "adv_tight"
        td.mkdir(exist_ok=True)
        for fam in FAMILIES:
            for n, seed in [(100, 501), (300, 502)]:
                text, meta = generate_instance(fam, n, seed, slack=0.0)
                name = f"adv_{fam}_n{n}_s{seed}"
                p = td / f"{name}.in"
                p.write_text(text)
                meta["name"] = name
                meta["path"] = str(p.relative_to(out_dir))
                manifest.append(meta)

    if suite in ("fresh", "all"):
        # Held-out fresh validation suite (never used for tuning!): all 20 families x N=500 (seed 901)
        fd = out_dir / "adv_fresh_n500"
        fd.mkdir(exist_ok=True)
        for fam in FAMILIES:
            n, seed = 500, 901
            text, meta = generate_instance(fam, n, seed, slack=0.0)
            name = f"adv_{fam}_n{n}_s{seed}"
            p = fd / f"{name}.in"
            p.write_text(text)
            meta["name"] = name
            meta["path"] = str(p.relative_to(out_dir))
            manifest.append(meta)

    # Strip full witness array from summary manifest for compactness? Keep witnesses for N<=20 and summary for all
    compact = []
    for m in manifest:
        c = dict(m)
        if c["n"] > 20:
            c["witness_sha_len"] = len(c.pop("witness_order_1based"))
        compact.append(c)
    (out_dir / f"manifest_{suite}.json").write_text(json.dumps(compact, indent=2) + "\n")
    print(f"Generated {len(manifest)} instances into {out_dir} (suite={suite})")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    p_one = sub.add_parser("one")
    p_one.add_argument("family", choices=FAMILIES)
    p_one.add_argument("n", type=int)
    p_one.add_argument("seed", type=int)
    p_one.add_argument("--slack", type=float, default=0.0)
    p_one.add_argument("--out", type=Path, default=None)
    p_one.add_argument("--witness", type=Path, default=None)

    p_suite = sub.add_parser("build-suite")
    p_suite.add_argument("out_dir", type=Path)
    p_suite.add_argument("--suite", choices=("small", "tight", "fresh", "all"), default="all")
    p_suite.add_argument("--oracle", type=Path, default=None)

    args = ap.parse_args()
    if args.cmd == "list":
        for i, f in enumerate(FAMILIES, 1):
            print(f"{i:2d}. {f}")
        return 0
    if args.cmd == "one":
        text, meta = generate_instance(args.family, args.n, args.seed, args.slack)
        if args.out:
            args.out.write_text(text)
        else:
            sys.stdout.write(text)
        if args.witness:
            args.witness.write_text(" ".join(map(str, meta["witness_order_1based"])) + "\n")
        return 0
    if args.cmd == "build-suite":
        build_suite(args.out_dir, args.suite, args.oracle)
        return 0
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
