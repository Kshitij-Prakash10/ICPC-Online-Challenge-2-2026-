"""Deterministic fixtures, planted generators, and an exhaustive score oracle."""
from dataclasses import dataclass
from itertools import permutations
from math import exp
from random import Random
from pathlib import Path


@dataclass
class Instance:
    initial: int
    budget: int
    agents: list
    gain: list
    risk: list
    edges: list
    windows: list

    @property
    def n(self):
        return len(self.agents)

    def cost(self, order):
        context = self.initial
        cost = 0
        for i in order:
            _, output, price_in, price_out = self.agents[i]
            cost += context * price_in + output * price_out
            context += output
        return cost

    def structural(self, order):
        if sorted(order) != list(range(self.n)):
            return False
        pos = [0] * self.n
        for k, i in enumerate(order, 1):
            pos[i] = k
        return (all(lo <= pos[i] <= hi for i, (lo, hi) in enumerate(self.windows))
                and all(pos[i] < pos[j] for i, j in self.edges))

    def points(self, order):
        if not self.structural(order) or (cost := self.cost(order)) > self.budget:
            return None
        q = sum(a[0] for a in self.agents)
        g = sum(self.gain[i][j] for i, j in zip(order, order[1:]))
        e = sum(self.risk[i][j] for i, j in zip(order, order[1:]))
        upper = q + 100_000 * (self.n - 1)
        return 100 * ((q + g) / upper if upper else 1) * exp(-cost / self.budget - 0.000002 * e)

    def encode(self):
        def real(value):
            return f'{value // 1000}.{value % 1000:03d}'

        lines = [f'{self.n} {self.initial} {self.budget}']
        lines += [f'{real(q)} {o} {w} {p}' for q, o, w, p in self.agents]
        lines += [' '.join(map(real, row)) for matrix in (self.gain, self.risk) for row in matrix]
        lines += [str(len(self.edges))]
        lines += [f'{i+1} {j+1}' for i, j in self.edges]
        lines += [f'{lo} {hi}' for lo, hi in self.windows]
        return '\n'.join(lines) + '\n'

    @classmethod
    def parse(cls, data):
        tokens = iter(data.split())

        def integer():
            return int(next(tokens))

        def real():
            integral, _, frac = next(tokens).partition('.')
            return int(integral) * 1000 + int(frac.ljust(3, '0'))

        n, initial, budget = integer(), integer(), integer()
        agents = [(real(), integer(), integer(), integer()) for _ in range(n)]
        gain, risk = ([[real() for _ in range(n)] for _ in range(n)] for _ in range(2))
        edges = [(integer() - 1, integer() - 1) for _ in range(integer())]
        return cls(initial, budget, agents, gain, risk, edges, [(integer(), integer()) for _ in range(n)])


def oracle(instance):
    if instance.n > 9:
        raise ValueError('The exhaustive oracle supports N <= 9')
    best_order, best_points = None, -1
    for order in permutations(range(instance.n)):
        points = instance.points(order)
        if points is not None and points > best_points:
            best_order, best_points = order, points
    return best_order, best_points


def generate(family, n, seed):
    rng = Random(seed)
    plant = list(range(n))
    rng.shuffle(plant)
    loose = family in ('gain', 'risk')
    agents = [(rng.randint(0, 100_000), rng.randrange(50_001), rng.randint(1, 10000),
               rng.randint(1, 10000)) for _ in plant]
    width = max(1, int(n * (0.55 if loose else 0.18)))
    windows = [None] * n
    for k, i in enumerate(plant, 1):
        windows[i] = (max(1, k - rng.randrange(width + 1)),
                      min(n, k + rng.randrange(width + 1)))
    edges = [(i, plant[b]) for a, i in enumerate(plant) for b in range(a + 1, n)
             if rng.random() < min(0.20, (4 if loose else 10) / n)]
    if len(edges) > 5000:
        edges = rng.sample(edges, 5000)
    gain, risk = [[0] * n for _ in plant], [[0] * n for _ in plant]
    for i in plant:
        for j in plant:
            if i != j:
                gain[i][j] = rng.randrange(100_001) if family in ('gain', 'mixed') else 25_000 + rng.randrange(3001)
                risk[i][j] = rng.randrange(1001) if family in ('risk', 'mixed') else 500 + rng.randrange(21)
    for i, j in zip(plant, plant[1:]):
        if family in ('gain', 'mixed'):
            gain[i][j] = rng.randint(85_000, 100_000)
        if family in ('risk', 'mixed'):
            risk[i][j] = rng.randint(0, 50) if family == 'risk' else rng.randint(900, 1000)
    instance = Instance(rng.randint(1, 200000), 10**15, agents, gain, risk, edges, windows)
    planted_cost = instance.cost(plant)
    if family == 'cost':
        if n <= 9:
            instance.budget = min(instance.cost(order) for order in permutations(plant) if instance.structural(order))
        else:
            instance.budget = planted_cost
    elif family == 'mixed':
        instance.budget = planted_cost + planted_cost // 30
    assert instance.structural(plant)
    return instance


def fixtures():
    fixtures_dir = Path(__file__).resolve().parent / 'fixtures'
    for i in (1, 2):
        yield f'sample{i}', Instance.parse((fixtures_dir / f'sample{i}.in').read_text())
    yield 'first-slot', Instance(1, 2, [(0, 0, 1, 1)] * 2, [[0, 0], [0, 0]],
                                 [[0, 0], [0, 0]], [], [(1, 1), (1, 2)])
    yield 'zero-singleton', Instance(1, 1, [(0, 0, 1, 1)], [[0]], [[0]], [], [(1, 1)])
    yield 'directed-path', Instance(1, 3, [(0, 0, 1, 1)] * 3,
                                     [[0, 0, 9_000], [100_000, 0, 0], [0, 100_000, 0]],
                                     [[0, 200, 1000], [0, 0, 500], [500, 0, 0]],
                                     [], [(1, 3)] * 3)
    n = 500
    yield 'maximum-cost', Instance(200_000, 63_625_000_000_000,
                                  [(100_000, 50_000, 10_000, 10_000)] * n,
                                  [[0] * n] * n, [[0] * n] * n,
                                  [(i, i+1) for i in range(n-1)], [(1, n)] * n)
