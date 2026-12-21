# statement-family generator: gen.py family N seed B_or_0 [dense]
import sys, random
fam, n, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
B = int(sys.argv[4]) if len(sys.argv) > 4 else 0
rng = random.Random(seed * 1000 + n * 7 + hash(fam) % 1000)
rng = random.Random(f"{fam}-{n}-{seed}")
L0 = rng.randint(1, 200000)
plant = list(range(n)); rng.shuffle(plant)
pos = {a: k for k, a in enumerate(plant)}
ag = [(rng.randint(0, 100000), rng.randint(0, 50000), rng.randint(1, 10000), rng.randint(1, 10000)) for _ in range(n)]
# precedence: random edges consistent with plant; density varies by seed
m_target = min(5000, [0, n // 2, n, 2 * n, 4 * n][seed % 5])
edges = set()
tries = 0
while len(edges) < m_target and tries < 50 * m_target + 10:
    tries += 1
    a, b = rng.sample(range(n), 2)
    if pos[a] > pos[b]: a, b = b, a
    if pos[b] - pos[a] > max(2, n // 4): continue
    edges.add((a, b))
edges = list(edges)
# windows: fraction constrained, width random
frac = [0.0, 0.2, 0.5, 0.3, 0.8][(seed // 5) % 5]
win = []
for i in range(n):
    k = pos[i] + 1
    if rng.random() < frac:
        w = rng.randint(1, max(1, n // 4))
        win.append((max(1, k - rng.randint(0, w)), min(n, k + rng.randint(0, w))))
    else:
        win.append((1, n))
def real(v): return f"{v // 1000}.{v % 1000:03d}"
if fam == 'cost':
    S = lambda: rng.randint(0, 100000); R = lambda: rng.randint(0, 1000)
elif fam == 'collab':
    # rich S: heavy upper tail
    S = lambda: min(100000, int(100000 * rng.random() ** 0.5)); R = lambda: rng.randint(0, 300)
elif fam == 'risk':
    base = rng.randint(20000, 60000)
    S = lambda: base + rng.randint(-2000, 2000); R = lambda: rng.randint(0, 1000)
out = []
out.append(f"{n} {L0} {B if B else 1}")
for q, o, pi, po in ag: out.append(f"{real(q)} {o} {pi} {po}")
for i in range(n): out.append(" ".join("0" if i == j else real(S()) for j in range(n)))
for i in range(n): out.append(" ".join("0" if i == j else real(R()) for j in range(n)))
out.append(str(len(edges)))
for a, b in edges: out.append(f"{a+1} {b+1}")
for l, r in win: out.append(f"{l} {r}")
sys.stdout.write("\n".join(out) + "\n")
