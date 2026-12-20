#!/usr/bin/env python3
"""Relabel the agents of a Problem A instance with a seeded random permutation.

usage: permute_ids.py IN OUT SEED

Agent i of IN becomes agent perm[i] of OUT. Rows of (Q, O, p_in, p_out), both N x N matrices,
the edge list and the windows are permuted consistently, and the edge list is shuffled, so the
instance is the same problem with different numbering: costs, scores and feasibility of
corresponding orders are identical. Real-valued tokens are copied verbatim.
"""
import random, sys

src, dst, seed = sys.argv[1], sys.argv[2], int(sys.argv[3])
tok = open(src).read().split()
it = iter(tok)
N, L0, B = next(it), next(it), next(it)
n = int(N)
rows = [[next(it) for _ in range(4)] for _ in range(n)]
S = [[next(it) for _ in range(n)] for _ in range(n)]
R = [[next(it) for _ in range(n)] for _ in range(n)]
M = int(next(it))
E = [(int(next(it)) - 1, int(next(it)) - 1) for _ in range(M)]
win = [(next(it), next(it)) for _ in range(n)]
rnd = random.Random(f"permute:{seed}")
perm = list(range(n)); rnd.shuffle(perm)          # old id -> new id
inv = [0] * n
for o, nw in enumerate(perm): inv[nw] = o         # new id -> old id
out = [f"{N} {L0} {B}"]
for nw in range(n): out.append(" ".join(rows[inv[nw]]))
for a in range(n): out.append(" ".join(S[inv[a]][inv[b]] for b in range(n)))
for a in range(n): out.append(" ".join(R[inv[a]][inv[b]] for b in range(n)))
E2 = [(perm[u], perm[v]) for u, v in E]; rnd.shuffle(E2)
out.append(str(M))
for u, v in E2: out.append(f"{u+1} {v+1}")
for nw in range(n): out.append(" ".join(win[inv[nw]]))
open(dst, "w").write("\n".join(out) + "\n")
