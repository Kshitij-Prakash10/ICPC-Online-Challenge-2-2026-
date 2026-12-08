# Local Scorer Guide & Technical Audit (`problem-a-local_scorer.zip`)

> **Back to Main Problem Documentation:** [`README.md`](./README.md)  
> **Scorer Source File:** [`files/local_scorer.cpp`](./files/local_scorer.cpp)

---

## 1. Overview of Provided Contest Material

The contest attachment `problem-a-local_scorer.zip` unpacks a single reference C++17 evaluation program:

```text
files/
└── local_scorer.cpp    (89 lines, 3,764 bytes)
```

`local_scorer.cpp` validates a candidate execution order against a problem instance file and computes the exact contest score (to 10 decimal places) using the same validity checks and scoring formula described in the problem statement.

---

## 2. Compilation & Usage

### Compile
From the repository root on Linux / macOS:
```bash
g++ -O2 -std=c++17 -Wall -Wextra files/local_scorer.cpp -o local_scorer
```

### Run
```bash
./local_scorer <INSTANCE_FILE> <OUTPUT_FILE>
```

### Sample Output (Valid Solution — Example 1)
```text
valid: yes
cost: 113 / 150
gain: 35.000000
risk: 0.090000
points: 14.0714859355
```

### Sample Output (Invalid Solution)
```text
valid: no
reason: token-cost budget exceeded
points: 0.0000000000
```

---

## 3. Exit Codes (For Automated Benchmarking Scripts)

`local_scorer` uses distinct process exit codes so test runners can distinguish invalid solutions from I/O errors:

| Exit Code | Meaning | Output Behavior |
| :---: | :--- | :--- |
| **`0`** | **Valid execution order** | Prints `valid: yes`, `cost`, `gain`, `risk`, and `points` to `stdout`. |
| **`1`** | **Invalid execution order (0 pts)** | Prints `valid: no`, `reason: <message>`, and `points: 0.0000000000` to `stdout`. |
| **`2`** | **Usage or file error** | Wrong argument count (`argc != 3`), missing input/output file, or unreadable `(N, L0, B)` header; prints error to `stderr`. |

---

## 4. Important Technical Points from Auditing `local_scorer.cpp`

### 4.1 Exact Validation Pipeline & Failure Reasons
`local_scorer.cpp` checks candidate outputs in **strict sequential order** and halts on the first violation:

1. **Token Count Check (`lines 46–48`):**
   - Reads $N$ whitespace-separated tokens. If EOF is reached early $\implies$ `not enough agent identifiers`.
2. **Strict Lexical Integer Format (`lines 49–52`):**
   - Token length must satisfy $1 \le \text{len} \le 10$ and every character must pass `std::isdigit`.
   - **Important:** Leading `+` signs (`+1`), negative signs, decimal points (`1.0`), or $>10$-character zero-padded tokens are **rejected** (`agent identifier is not a decimal integer`). Leading zeros up to 10 characters (e.g., `001`) are allowed.
3. **Agent Index Bounds (`lines 53–55`):**
   - Parsed integer must lie in $[1, N]$ $\implies$ otherwise `agent identifier outside [1,N]`.
4. **Permutation Uniqueness (`line 58`):**
   - Tracks `position[a]`; if nonzero $\implies$ `duplicate agent`.
5. **Position Interval Check (`line 59`):**
   - Verified immediately when reading the $k$-th token (`1`-indexed): requires `left[a] <= k <= right[a]` $\implies$ otherwise `position interval violated`.
6. **No Trailing Output Allowed (`lines 62–63`):**
   - Executes `if (out >> extra)` after reading $N$ tokens $\implies$ `extra output token`.
   - **Crucial Rule for Solvers:** Never log timing, scores, or debug text to `stdout`. Always write logs to `std::cerr`.
7. **Precedence DAG Check (`line 64`):**
   - Verifies `position[a] < position[b]` for all $M$ directed edges $(a, b)$ $\implies$ otherwise `precedence constraint violated`.
8. **Token-Cost Budget Check (`lines 66–77`):**
   - Accumulates total token cost and checks `cost <= budget` $\implies$ otherwise `token-cost budget exceeded`.

---

### 4.2 Data Types & Precision Guarantees
Matching the scorer's exact arithmetic prevents subtle discrepancy bugs:

- **64-bit Exact Integer Cost (`long long`):**
  - `initial` ($L_0$), `budget` ($B$), `length[i]` ($O_i$), `pin[i]`, `pout[i]`, `context` ($T_k$), and `cost` are all `long long`.
  - Even on worst-case instances ($N = 500$, $L_0 = 200\,000$, $O_i = 50\,000$, $p^{\text{in}}_i = p^{\text{out}}_i = 10\,000$), total cost never exceeds $\approx 1.26 \times 10^{14} \ll 9.22 \times 10^{18}$ (`LLONG_MAX`), so `long long` **cannot overflow** and checks `cost <= budget` without floating-point rounding error.
- **Extended-Precision Floating Point (`long double`):**
  - `q[i]`, `qsum`, `gain[i][j]`, `risk[i][j]`, `total_gain`, `total_risk`, and the final formula use `long double` (`80-bit` x87 extended precision on x86-64 Linux):
    ```cpp
    const long double upper = qsum + 100.0L * (n - 1);
    const long double quality = upper == 0 ? 1 : (qsum + total_gain) / upper;
    const long double points = 100.0L * quality * std::exp(-static_cast<long double>(cost) / budget)
                             * std::exp(-0.002L * total_risk);
    ```
  - **Edge Case Guard (`line 79`):** Explicitly handles `upper == 0` ($N = 1$ and $Q_1 = 0$) by setting `quality = 1` instead of dividing `0 / 0`.

---

### 4.3 What `local_scorer.cpp` Does *Not* Do (Caveats for Local Testing)

1. **No Input Instance Validation:**
   - `local_scorer.cpp` assumes the `INSTANCE` file is already a valid test case. It does **not** verify parameter bounds ($N \le 500$, $R_{i,j} \le 1$), decimal formatting rules, $S_{i,i} = R_{i,i} = 0$, DAG acyclicity, or whether a feasible budget-compliant permutation exists.
   - **Implication for Test Generators:** When writing a custom synthetic test generator (`gen.cpp`), construct each test around a **planted permutation $\pi^*$** (generating precedences $u \to v$ only when $\text{pos}^*(u) < \text{pos}^*(v)$, intervals containing $\text{pos}^*(i)$, and budget $B \ge \text{Cost}(\pi^*)$) so feasibility is guaranteed.
2. **No Bundled `.in` Test Cases:**
   - The zip archive contains only `files/local_scorer.cpp`; all local stress-test and benchmark instances must be extracted from the two statement examples or generated synthetically.
3. **Standard Stream I/O Speed:**
   - `local_scorer.cpp` reads matrices via `std::ifstream >> long double`, which takes ~80–120 ms on $N = 500$ instances—fine for offline scoring, whereas our actual contest solver should use a fast buffered byte parser (`fread`) into fixed-point integers (`x1000`) to preserve CPU time for optimization.
