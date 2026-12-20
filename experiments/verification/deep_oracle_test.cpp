// Independent C++ deep differential oracle for solver-merged/main.cpp internals.
// Includes solver-merged/main.cpp directly (renaming main) so the EXACT production
// code is verified under both -O2 and -fsanitize=address,undefined.
//
// Verifies:
//   1. fb::edfComplete and an::edfComplete vs exhaustive DFS on every prefix (N=3..7)
//   2. fb::slackFilter admissibility (0 false rejections) + exactness audit
//   3. fb::buildBound / incremental rowDiff admissibility (L <= true min) and leaf exactness
//   4. fb::windowDP exact optimality vs independent b! enumeration
//   5. fb::slotDP exact optimality vs independent b! enumeration (noncontiguous slots, multi-hop DAG)
//   6. Exhaustive legality & delta verification of fb::sweepBlock, fb::sweepSwap,
//      an::evalBlock, an::evalSwap, an::evalRev, and an::deltaLog.
#define main solver_merged_orig_main
#include "../../solver-merged/main.cpp"
#undef main

static mt19937_64 trng(20261220ULL);
static int trnd(int lo, int hi) { return lo + (int)(trng() % (ull)(hi - lo + 1)); }

static Instance makeRandomInst(int n, bool allowInfeasible, vector<int>& planted) {
    Instance I;
    I.N = n;
    I.L0 = trnd(1, 500);
    planted.resize(n);
    iota(planted.begin(), planted.end(), 0);
    shuffle(planted.begin(), planted.end(), trng);
    vector<int> ppos(n);
    for (int k = 0; k < n; ++k) ppos[planted[k]] = k;

    I.Q.resize(n); I.O.resize(n); I.W.resize(n); I.PO.resize(n);
    for (int i = 0; i < n; ++i) {
        I.Q[i] = trnd(0, 3) == 0 ? 0 : trnd(0, 100000);
        I.O[i] = trnd(0, 4) == 0 ? 0 : trnd(1, 50000);
        I.W[i] = trnd(1, 10000);
        I.PO[i] = trnd(1, 10000);
    }
    I.S.assign((size_t)n * n, 0);
    I.R.assign((size_t)n * n, 0);
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (i != j) {
                I.S[(size_t)i * n + j] = trnd(0, 2) == 0 ? 0 : trnd(0, 100000);
                I.R[(size_t)i * n + j] = trnd(0, 1000);
            }
    int dens = trnd(0, 4);
    for (int a = 0; a < n; ++a)
        for (int b = a + 1; b < n; ++b)
            if (trnd(0, 9) < dens) I.edges.push_back({planted[a], planted[b]});
    I.M = (int)I.edges.size();

    I.lo.resize(n); I.hi.resize(n);
    for (int i = 0; i < n; ++i) {
        if (allowInfeasible && trnd(0, 2) == 0) {
            int a = trnd(0, n - 1), b = trnd(0, n - 1);
            if (a > b) swap(a, b);
            I.lo[i] = a; I.hi[i] = b;
        } else {
            int p = ppos[i], kind = trnd(0, 4);
            if (kind == 0) { I.lo[i] = I.hi[i] = p; }
            else if (kind <= 2) { I.lo[i] = max(0, p - trnd(0, 2)); I.hi[i] = min(n - 1, p + trnd(0, 2)); }
            else { I.lo[i] = 0; I.hi[i] = n - 1; }
        }
    }
    // Budget large enough for structural cost checks
    I.B = (ll)1e15;
    return I;
}

static void loadBothNamespaces(const Instance& I) {
    g_inst = I;
    fb::loadInstance();
    fb::best = fb::Record{};
    fb::cheapest = fb::Record{};
    fb::firstFeasibleT = -1;
    fb::firstFeasibleSrc = "none";

    an::N = I.N; an::L0 = I.L0; an::B = I.B;
    an::Qk = I.Q; an::O = I.O; an::W = I.W; an::Pout = I.PO;
    an::Qsum = 0; for (int i = 0; i < I.N; ++i) an::Qsum += an::Qk[i];
    an::Sm = I.S; an::Rm = I.R; an::edges = I.edges;
    an::lo0.resize(I.N); an::hi0.resize(I.N);
    for (int i = 0; i < I.N; ++i) { an::lo0[i] = I.lo[i] + 1; an::hi0[i] = I.hi[i] + 1; }
}

static ll exactCostFromScratch(const Instance& I, const vector<int>& perm) {
    ll ctx = I.L0, c = 0;
    for (int a : perm) { c += I.W[a] * ctx + I.PO[a] * I.O[a]; ctx += I.O[a]; }
    return c;
}

static bool exactStructFromScratch(const Instance& I, const vector<int>& perm) {
    if ((int)perm.size() != I.N) return false;
    vector<int> pos(I.N, -1);
    for (int k = 0; k < I.N; ++k) {
        int a = perm[k];
        if (a < 0 || a >= I.N || pos[a] != -1) return false;
        if (k < I.lo[a] || k > I.hi[a]) return false;
        pos[a] = k;
    }
    for (auto& e : I.edges) if (pos[e.first] >= pos[e.second]) return false;
    return true;
}

int main() {
    ll failures = 0;

    // ---------------------------------------------------------
    // 1. Prefix EDF, slackFilter, and admissible lower bound (N=3..7)
    // ---------------------------------------------------------
    ll prefixCases = 0, prefixesChecked = 0, edfFbErr = 0, edfAnErr = 0;
    ll boundViol = 0, leafErr = 0, slackFalseReject = 0, slackFalseAccept = 0;
    for (int tc = 0; tc < 120; ++tc) {
        int n = trnd(3, 7);
        bool wild = (tc % 3 == 0);
        vector<int> planted;
        Instance I = makeRandomInst(n, wild, planted);
        loadBothNamespaces(I);
        bool fbOk = fb::buildStructure();
        bool anOk = an::buildStructure();
        if (fbOk != anOk) {
            fprintf(stderr, "FAIL buildStructure mismatch fb=%d an=%d tc=%d\n", (int)fbOk, (int)anOk, tc);
            ++failures; continue;
        }
        // Exhaustive min completion from any prefix
        vector<int> seq; vector<char> used(n, 0);
        function<ll(void)> minComp = [&]() -> ll {
            int k = (int)seq.size();
            if (k == n) return exactStructFromScratch(I, seq) ? exactCostFromScratch(I, seq) : LLONG_MAX;
            ll bestc = LLONG_MAX;
            for (int x = 0; x < n; ++x) {
                if (used[x] || k < I.lo[x] || k > I.hi[x]) continue;
                bool ok = true;
                for (auto& e : I.edges) if (e.second == x && !used[e.first]) { ok = false; break; }
                if (!ok) continue;
                used[x] = 1; seq.push_back(x);
                bestc = min(bestc, minComp());
                seq.pop_back(); used[x] = 0;
            }
            return bestc;
        };
        ll rootMin = minComp();
        if (!fbOk) {
            if (rootMin != LLONG_MAX) {
                fprintf(stderr, "FAIL buildStructure declared infeasible but valid order exists tc=%d\n", tc);
                ++failures;
            }
            continue;
        }
        ++prefixCases;
        fb::smithRank.assign(n, 0);
        {
            vector<int> ord(n); iota(ord.begin(), ord.end(), 0);
            sort(ord.begin(), ord.end(), fb::smithLess);
            for (int r = 0; r < n; ++r) fb::smithRank[ord[r]] = r;
        }
        fb::buildBound();

        vector<ll> rd = fb::rowDiff0; ll L = fb::rootL;
        fb::BS placed; vector<int> cnt;
        function<void(void)> rec = [&]() {
            int k = (int)seq.size();
            ll mc = minComp();
            bool comp = (mc != LLONG_MAX);
            bool efb = fb::edfComplete(seq, nullptr, 0);
            bool ean = an::edfComplete(used, k, nullptr);
            if (efb != comp) ++edfFbErr;
            if (ean != comp) ++edfAnErr;
            ++prefixesChecked;
            if (!comp) return;
            if (L > mc) ++boundViol;
            if (k == n) {
                if (L != mc) ++leafErr;
                return;
            }
            int dstar = fb::slackFilter(placed, k, cnt);
            for (int x = 0; x < n; ++x) {
                if (used[x] || k < I.lo[x] || k > I.hi[x]) continue;
                bool ok = true;
                for (auto& e : I.edges) if (e.second == x && !used[e.first]) { ok = false; break; }
                if (!ok) continue;
                used[x] = 1; seq.push_back(x);
                ll sub = minComp();
                bool subComp = (sub != LLONG_MAX);
                bool filtered = (dstar < 0 || fb::hi[x] > dstar || fb::lo[x] > k);
                if (filtered && subComp) ++slackFalseReject;
                if (!filtered && !subComp) ++slackFalseAccept;
                vector<ll> save = rd; ll Ls = L;
                L += rd[x]; placed[x] = 1;
                for (int y = 0; y < n; ++y) if (!placed[y]) rd[y] -= fb::D[(size_t)y * n + x];
                rec();
                rd = save; L = Ls; placed[x] = 0;
                seq.pop_back(); used[x] = 0;
            }
        };
        rec();
    }
    failures += edfFbErr + edfAnErr + boundViol + leafErr + slackFalseReject;
    printf("[1] Prefix EDF & Bound: cases=%lld prefixes=%lld edf_fb_err=%lld edf_an_err=%lld "
           "bound_viol=%lld leaf_err=%lld slack_false_reject=%lld slack_false_accept=%lld\n",
           prefixCases, prefixesChecked, edfFbErr, edfAnErr, boundViol, leafErr, slackFalseReject, slackFalseAccept);

    // ---------------------------------------------------------
    // 2. Exact windowDP and slotDP optimality vs independent b! enumeration
    // ---------------------------------------------------------
    ll winChecks = 0, winImp = 0, winErr = 0;
    ll slotChecks = 0, slotImp = 0, slotErr = 0;
    for (int tc = 0; tc < 120; ++tc) {
        int n = trnd(8, 22);
        vector<int> planted;
        Instance I = makeRandomInst(n, false, planted);
        loadBothNamespaces(I);
        assert(fb::buildStructure());
        fb::Sol base; base.load(planted);
        // Perform a few random legal moves to start from non-planted states too
        for (int q = 0; q < 5; ++q) fb::randomMove(base, max(1, n / 2));

        // 2a. Check 4 windows per instance
        for (int w = 0; w < 4; ++w) {
            int b = trnd(2, min(n, 7));
            int st = trnd(0, n - b);
            fb::Sol s = base;
            ll before = s.C;
            bool imp = fb::windowDP(s, st, b);
            // Independent brute-force over all b! permutations of base.p[st..st+b-1]
            vector<int> sub(base.p.begin() + st, base.p.begin() + st + b);
            sort(sub.begin(), sub.end());
            ll exactBest = LLONG_MAX;
            vector<int> cand = base.p;
            do {
                for (int i = 0; i < b; ++i) cand[st + i] = sub[i];
                if (exactStructFromScratch(I, cand)) exactBest = min(exactBest, exactCostFromScratch(I, cand));
            } while (next_permutation(sub.begin(), sub.end()));
            ++winChecks;
            if (imp) ++winImp;
            if (s.C != exactBest || !exactStructFromScratch(I, s.p) || (imp != (exactBest < before))) {
                fprintf(stderr, "FAIL windowDP tc=%d n=%d st=%d b=%d before=%lld got=%lld exact=%lld imp=%d\n",
                        tc, n, st, b, before, s.C, exactBest, (int)imp);
                ++winErr;
            }
        }

        // 2b. Check 4 arbitrary noncontiguous slot subsets per instance
        for (int w = 0; w < 4; ++w) {
            int b = trnd(2, min(n, 7));
            vector<int> allSlots(n); iota(allSlots.begin(), allSlots.end(), 0);
            shuffle(allSlots.begin(), allSlots.end(), trng);
            vector<int> slots(allSlots.begin(), allSlots.begin() + b);
            sort(slots.begin(), slots.end());
            fb::Sol s = base;
            ll before = s.C;
            bool imp = fb::slotDP(s, slots);
            // Independent brute-force over all b! reassignments of agents in slots
            vector<int> sub(b);
            for (int i = 0; i < b; ++i) sub[i] = base.p[slots[i]];
            sort(sub.begin(), sub.end());
            ll exactBest = LLONG_MAX;
            vector<int> cand = base.p;
            do {
                for (int i = 0; i < b; ++i) cand[slots[i]] = sub[i];
                if (exactStructFromScratch(I, cand)) exactBest = min(exactBest, exactCostFromScratch(I, cand));
            } while (next_permutation(sub.begin(), sub.end()));
            ++slotChecks;
            if (imp) ++slotImp;
            if (s.C != exactBest || !exactStructFromScratch(I, s.p) || (imp != (exactBest < before))) {
                fprintf(stderr, "FAIL slotDP tc=%d n=%d b=%d before=%lld got=%lld exact=%lld imp=%d\n",
                        tc, n, b, before, s.C, exactBest, (int)imp);
                ++slotErr;
            }
        }
    }
    failures += winErr + slotErr + fb::dpBad;
    printf("[2] Exact DP Optimality: windowDP=%lld (imp=%lld err=%lld) slotDP=%lld (imp=%lld err=%lld) dpBad=%lld\n",
           winChecks, winImp, winErr, slotChecks, slotImp, slotErr, fb::dpBad);

    // ---------------------------------------------------------
    // 3. Exhaustive move-delta & legality checks for ALL fb & an neighborhoods
    // ---------------------------------------------------------
    ll fbBlkChk = 0, fbSwpChk = 0, anBlkChk = 0, anSwpChk = 0, anRevChk = 0, dlogChk = 0, mvErr = 0;
    for (int tc = 0; tc < 120; ++tc) {
        int n = trnd(4, 12);
        vector<int> planted;
        Instance I = makeRandomInst(n, false, planted);
        // Set realistic finite budget for deltaLog checks
        ll pc = exactCostFromScratch(I, planted);
        I.B = max<ll>(1, pc * 2);
        loadBothNamespaces(I);
        assert(fb::buildStructure() && an::buildStructure());
        fb::Sol fs; fs.load(planted);
        an::State as; as.init(planted);

        // 3a. Exhaustive an::evalBlock (L=1..4, every a, every t)
        for (int len = 1; len <= 4 && len < n; ++len) {
            for (int a = 0; a + len <= n; ++a) {
                for (int t = 0; t + len <= n; ++t) {
                    if (t == a) continue;
                    an::Mv mv;
                    bool lg = an::evalBlock(as, a, len, t, mv);
                    vector<int> q = as.ord;
                    an::applyRaw(q, mv);
                    an::Eval e = an::evaluate(q);
                    ++anBlkChk;
                    if (lg != e.structOk) {
                        fprintf(stderr, "FAIL an::evalBlock legality n=%d a=%d len=%d t=%d pred=%d actual=%d\n",
                                n, a, len, t, (int)lg, (int)e.structOk);
                        ++mvErr;
                    } else if (lg) {
                        if (as.C + mv.dC != e.cost || as.G + mv.dG != e.G || as.E + mv.dE != e.E) {
                            fprintf(stderr, "FAIL an::evalBlock delta\n"); ++mvErr;
                        }
                        // Also check deltaLog
                        ll H0 = an::Qsum + as.G, H1 = an::Qsum + e.G;
                        if (H0 > 0 && H1 > 0) {
                            double dl = an::deltaLog(as.G, mv.dG, mv.dC, mv.dE);
                            long double p0 = fb::pointsOf(as.G, as.C, as.E);
                            long double p1 = fb::pointsOf(e.G, e.cost, e.E);
                            long double ref = logl(p1) - logl(p0);
                            if (fabsl(ref - dl) > 1e-9L) { ++mvErr; fprintf(stderr, "FAIL deltaLog blk\n"); }
                            ++dlogChk;
                        }
                    }
                }
            }
        }

        // 3b. Exhaustive an::evalSwap (every i < j, j >= i+2)
        for (int i = 0; i < n; ++i) {
            for (int j = i + 2; j < n; ++j) {
                an::Mv mv;
                bool lg = an::evalSwap(as, i, j, mv);
                vector<int> q = as.ord;
                an::applyRaw(q, mv);
                an::Eval e = an::evaluate(q);
                ++anSwpChk;
                if (lg != e.structOk) { ++mvErr; fprintf(stderr, "FAIL an::evalSwap legality\n"); }
                else if (lg && (as.C + mv.dC != e.cost || as.G + mv.dG != e.G || as.E + mv.dE != e.E)) {
                    ++mvErr; fprintf(stderr, "FAIL an::evalSwap delta\n");
                }
            }
        }

        // 3c. Exhaustive an::evalRev (L=2..4, every a, every t including t==a)
        for (int len = 2; len <= 4 && len <= n; ++len) {
            for (int a = 0; a + len <= n; ++a) {
                for (int t = 0; t + len <= n; ++t) {
                    an::Mv mv;
                    bool lg = an::evalRev(as, a, len, t, mv);
                    vector<int> q = as.ord;
                    an::applyRaw(q, mv);
                    an::Eval e = an::evaluate(q);
                    ++anRevChk;
                    if (lg != e.structOk) {
                        fprintf(stderr, "FAIL an::evalRev legality n=%d a=%d len=%d t=%d pred=%d actual=%d\n",
                                n, a, len, t, (int)lg, (int)e.structOk);
                        ++mvErr;
                    } else if (lg) {
                        an::State s2 = as;
                        an::applyMove(s2, mv);
                        if (s2.ord != q || s2.C != e.cost || s2.G != e.G || s2.E != e.E) {
                            fprintf(stderr, "FAIL an::evalRev apply/delta\n"); ++mvErr;
                        }
                    }
                }
            }
        }

        // 3d. Exhaustive fb::sweepBlock (L=1..4, every a, dir=0) vs exact legality & deltas
        for (int len = 1; len <= 4 && len < n; ++len) {
            for (int a = 0; a + len <= n; ++a) {
                map<tuple<int,int,int>, ll> found;
                fb::sweepBlock(fs, a, len, n, 0, [&](int i, int j, int k, ll dC) {
                    found[{i, j, k}] = dC;
                    return true;
                });
                // Compare against every possible destination t != a
                for (int t = 0; t + len <= n; ++t) {
                    if (t == a) continue;
                    tuple<int,int,int> key = (t > a) ? make_tuple(a, a + len - 1, t + len - 1)
                                                     : make_tuple(t, a - 1, a + len - 1);
                    vector<int> q = fs.p;
                    auto [i, j, k] = key;
                    rotate(q.begin() + i, q.begin() + j + 1, q.begin() + k + 1);
                    fb::Eval e = fb::evaluate(q);
                    bool pred = found.count(key) > 0;
                    ++fbBlkChk;
                    if (pred != e.structural) {
                        fprintf(stderr, "FAIL fb::sweepBlock legality n=%d a=%d len=%d t=%d pred=%d actual=%d\n",
                                n, a, len, t, (int)pred, (int)e.structural);
                        ++mvErr;
                    } else if (pred) {
                        ll dG, dE; fb::edgeDelta(fs, i, j, k, dG, dE);
                        if (fs.C + found[key] != e.C || fs.G + dG != e.G || fs.E + dE != e.E) {
                            fprintf(stderr, "FAIL fb::sweepBlock delta\n"); ++mvErr;
                        }
                    }
                }
            }
        }

        // 3e. Exhaustive fb::sweepSwap (every a) vs exact legality & deltas
        for (int a = 0; a < n; ++a) {
            map<int, ll> found;
            fb::sweepSwap(fs, a, n, [&](int, int b, ll dC) { found[b] = dC; return true; });
            for (int b = a + 1; b < n; ++b) {
                vector<int> q = fs.p;
                swap(q[a], q[b]);
                fb::Eval e = fb::evaluate(q);
                bool pred = found.count(b) > 0;
                ++fbSwpChk;
                if (pred != e.structural) {
                    fprintf(stderr, "FAIL fb::sweepSwap legality n=%d a=%d b=%d pred=%d actual=%d\n",
                            n, a, b, (int)pred, (int)e.structural);
                    ++mvErr;
                } else if (pred) {
                    ll dG, dE; fb::swapEdgeDelta(fs, a, b, dG, dE);
                    if (fs.C + found[b] != e.C || fs.G + dG != e.G || fs.E + dE != e.E) {
                        fprintf(stderr, "FAIL fb::sweepSwap delta\n"); ++mvErr;
                    }
                }
            }
        }
    }
    failures += mvErr;
    printf("[3] Exhaustive Move Checks: an_blk=%lld an_swp=%lld an_rev=%lld fb_blk=%lld fb_swp=%lld dlog=%lld err=%lld\n",
           anBlkChk, anSwpChk, anRevChk, fbBlkChk, fbSwpChk, dlogChk, mvErr);
    printf("TOTAL FAILURES: %lld\n", failures);
    return failures ? 1 : 0;
}
