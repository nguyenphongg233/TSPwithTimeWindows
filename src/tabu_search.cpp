#include "tabu_search.hpp"
#include "evaluator.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>

namespace {

constexpr int64_t kInf64 = std::numeric_limits<int64_t>::max() / 4;
constexpr double kInfD   = std::numeric_limits<double>::max() / 4.0;

inline uint64_t splitmix64(uint64_t &x) noexcept {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

inline void pushArc(TabuArc *arr, int &cnt, int u, int v) noexcept {
    if (u >= 0 && v >= 0 && cnt < 4) {
        arr[cnt++] = {u, v};
    }
}

} // namespace

// ============================================================================
// 1. Direct O(N) Time-Warp Evaluation (V1 Fallback & Unit-Test Oracle)
// ============================================================================

SegmentSummary evaluateTourTimeWarpLinear(const std::vector<int> &tour,
                                          const Problem &prob) noexcept {
    if (tour.empty()) {
        return SegmentSummary{};
    }
    SegmentSummary acc = SegmentSummary::fromNode(tour[0], prob);
    for (size_t k = 1; k < tour.size(); ++k) {
        acc = concatSegments(acc, SegmentSummary::fromNode(tour[k], prob), prob);
    }
    return acc;
}

// ============================================================================
// 2. RouteTimeWarpIndex (Prefix/Suffix O(1) + Iterative Monoid Segment Tree)
// ============================================================================

void RouteTimeWarpIndex::build(const std::vector<int> &tour, const Problem &prob) {
    n_ = static_cast<int>(tour.size()) - 1;
    if (n_ < 0) return;

    pref_.resize(n_ + 1);
    suff_.resize(n_ + 1);

    size_ = 1;
    while (size_ < n_ + 1) size_ <<= 1;
    tree_.assign(static_cast<size_t>(2 * size_), SegNode{});

    // Leaves
    for (int k = 0; k <= n_; ++k) {
        SegmentSummary leaf = SegmentSummary::fromNode(tour[k], prob);
        tree_[size_ + k].fwd   = leaf;
        tree_[size_ + k].rev   = leaf;
        tree_[size_ + k].valid = true;
    }

    // Prefix summaries: pref_[k] = tour[0..k] + O(1) forward/reverse cost prefixes
    pref_[0] = tree_[size_].fwd;
    fwdCostPref_.assign(n_ + 1, 0);
    revCostPref_.assign(n_ + 1, 0);
    for (int k = 1; k <= n_; ++k) {
        pref_[k] = concatSegments(pref_[k - 1], tree_[size_ + k].fwd, prob);
        fwdCostPref_[k] = fwdCostPref_[k - 1] + prob.getTravel(tour[k - 1], tour[k]);
        revCostPref_[k] = revCostPref_[k - 1] + (k >= 2 ? prob.getTravel(tour[k], tour[k - 1]) : 0);
    }

    // Suffix summaries: suff_[k] = tour[k..n_]
    suff_[n_] = tree_[size_ + n_].fwd;
    for (int k = n_ - 1; k >= 0; --k) {
        suff_[k] = concatSegments(tree_[size_ + k].fwd, suff_[k + 1], prob);
    }

    // Short contiguous Or-opt blocks (len = 2, 3) — both forward and reversed!
    block2_.resize(n_ + 1);
    revBlock2_.resize(n_ + 1);
    for (int k = 1; k + 1 <= n_; ++k) {
        block2_[k]    = concatSegments(tree_[size_ + k].fwd, tree_[size_ + k + 1].fwd, prob);
        revBlock2_[k] = concatSegments(tree_[size_ + k + 1].rev, tree_[size_ + k].rev, prob);
    }
    block3_.resize(n_ + 1);
    revBlock3_.resize(n_ + 1);
    for (int k = 1; k + 2 <= n_; ++k) {
        block3_[k]    = concatSegments(block2_[k], tree_[size_ + k + 2].fwd, prob);
        revBlock3_[k] = concatSegments(tree_[size_ + k + 2].rev, revBlock2_[k], prob);
    }

    // Bottom-up build for iterative Segment Tree (storing both fwd & rev)
    for (int p = size_ - 1; p >= 1; --p) {
        const SegNode &lc = tree_[2 * p];
        const SegNode &rc = tree_[2 * p + 1];
        if (lc.valid && rc.valid) {
            tree_[p].fwd   = concatSegments(lc.fwd, rc.fwd, prob);
            tree_[p].rev   = concatSegments(rc.rev, lc.rev, prob);
            tree_[p].valid = true;
        } else if (lc.valid) {
            tree_[p] = lc;
        } else {
            tree_[p].valid = false;
        }
    }
}

SegmentSummary RouteTimeWarpIndex::queryFwd(int l, int r, const Problem &prob) const noexcept {
    if (l == r) return tree_[size_ + l].fwd;
    if (l == 0) return pref_[r];
    if (r == n_) return suff_[l];
    if (r == l + 1) return block2_[l];
    if (r == l + 2) return block3_[l];

    bool hasLeft = false, hasRight = false;
    SegmentSummary leftAcc, rightAcc;
    int L = l + size_;
    int R = r + size_;
    while (L <= R) {
        if (L & 1) {
            leftAcc = hasLeft ? concatSegments(leftAcc, tree_[L].fwd, prob) : tree_[L].fwd;
            hasLeft = true;
            ++L;
        }
        if (!(R & 1)) {
            rightAcc = hasRight ? concatSegments(tree_[R].fwd, rightAcc, prob) : tree_[R].fwd;
            hasRight = true;
            --R;
        }
        L >>= 1;
        R >>= 1;
    }
    if (!hasLeft) return rightAcc;
    if (!hasRight) return leftAcc;
    return concatSegments(leftAcc, rightAcc, prob);
}

SegmentSummary RouteTimeWarpIndex::queryRev(int l, int r, const Problem &prob) const noexcept {
    if (l == r) return tree_[size_ + l].rev;
    if (r == l + 1) {
        return concatSegments(tree_[size_ + r].rev, tree_[size_ + l].rev, prob);
    }

    // Forward order is: A1 (+) A2 (+) ... (+) B2 (+) B1
    // Reversed order must be: rev(B1) (+) rev(B2) (+) ... (+) rev(A2) (+) rev(A1)
    bool hasLeft = false, hasRight = false;
    SegmentSummary leftRevAcc;   // accumulates rev(A_k) (+) ... (+) rev(A1)
    SegmentSummary rightRevAcc;  // accumulates rev(B1) (+) ... (+) rev(B_k)
    int L = l + size_;
    int R = r + size_;
    while (L <= R) {
        if (L & 1) {
            leftRevAcc = hasLeft ? concatSegments(tree_[L].rev, leftRevAcc, prob) : tree_[L].rev;
            hasLeft = true;
            ++L;
        }
        if (!(R & 1)) {
            rightRevAcc = hasRight ? concatSegments(rightRevAcc, tree_[R].rev, prob) : tree_[R].rev;
            hasRight = true;
            --R;
        }
        L >>= 1;
        R >>= 1;
    }
    if (!hasRight) return leftRevAcc;
    if (!hasLeft) return rightRevAcc;
    return concatSegments(rightRevAcc, leftRevAcc, prob);
}

SegmentSummary RouteTimeWarpIndex::evalRelocate(int fromPos,
                                                int afterPos,
                                                const Problem &prob) const noexcept {
    if (fromPos < afterPos) {
        // [0..from-1] (+) [from+1..after] (+) [from] (+) [after+1..n]
        SegmentSummary res = concatSegments(pref_[fromPos - 1],
                                            queryFwd(fromPos + 1, afterPos, prob),
                                            prob);
        res = concatSegments(res, tree_[size_ + fromPos].fwd, prob);
        if (afterPos < n_) {
            res = concatSegments(res, suff_[afterPos + 1], prob);
        }
        return res;
    } else {
        // afterPos < fromPos - 1
        // [0..after] (+) [from] (+) [after+1..from-1] (+) [from+1..n]
        SegmentSummary res = concatSegments(pref_[afterPos],
                                            tree_[size_ + fromPos].fwd,
                                            prob);
        res = concatSegments(res, queryFwd(afterPos + 1, fromPos - 1, prob), prob);
        if (fromPos < n_) {
            res = concatSegments(res, suff_[fromPos + 1], prob);
        }
        return res;
    }
}

SegmentSummary RouteTimeWarpIndex::evalOrOpt(int fromPos,
                                             int len,
                                             int afterPos,
                                             const Problem &prob) const noexcept {
    const SegmentSummary &blk = (len == 2) ? block2_[fromPos] : block3_[fromPos];
    if (afterPos >= fromPos + len) {
        SegmentSummary res = concatSegments(pref_[fromPos - 1],
                                            queryFwd(fromPos + len, afterPos, prob),
                                            prob);
        res = concatSegments(res, blk, prob);
        if (afterPos < n_) {
            res = concatSegments(res, suff_[afterPos + 1], prob);
        }
        return res;
    } else {
        SegmentSummary res = concatSegments(pref_[afterPos], blk, prob);
        res = concatSegments(res, queryFwd(afterPos + 1, fromPos - 1, prob), prob);
        if (fromPos + len <= n_) {
            res = concatSegments(res, suff_[fromPos + len], prob);
        }
        return res;
    }
}

SegmentSummary RouteTimeWarpIndex::evalRevOrOpt(int fromPos,
                                                int len,
                                                int afterPos,
                                                const Problem &prob) const noexcept {
    const SegmentSummary &blk = (len == 2) ? revBlock2_[fromPos] : revBlock3_[fromPos];
    if (afterPos >= fromPos + len) {
        SegmentSummary res = concatSegments(pref_[fromPos - 1],
                                            queryFwd(fromPos + len, afterPos, prob),
                                            prob);
        res = concatSegments(res, blk, prob);
        if (afterPos < n_) {
            res = concatSegments(res, suff_[afterPos + 1], prob);
        }
        return res;
    } else {
        SegmentSummary res = concatSegments(pref_[afterPos], blk, prob);
        res = concatSegments(res, queryFwd(afterPos + 1, fromPos - 1, prob), prob);
        if (fromPos + len <= n_) {
            res = concatSegments(res, suff_[fromPos + len], prob);
        }
        return res;
    }
}

SegmentSummary RouteTimeWarpIndex::evalSwap(int i, int j, const Problem &prob) const noexcept {
    // 1 <= i < j <= n_
    // [0..i-1] (+) [j] (+) [i+1..j-1] (+) [i] (+) [j+1..n]
    SegmentSummary res = concatSegments(pref_[i - 1], tree_[size_ + j].fwd, prob);
    if (i + 1 <= j - 1) {
        res = concatSegments(res, queryFwd(i + 1, j - 1, prob), prob);
    }
    res = concatSegments(res, tree_[size_ + i].fwd, prob);
    if (j < n_) {
        res = concatSegments(res, suff_[j + 1], prob);
    }
    return res;
}

SegmentSummary RouteTimeWarpIndex::evalTwoOpt(int l, int r, const Problem &prob) const noexcept {
    // 1 <= l < r <= n_
    // [0..l-1] (+) rev(l..r) (+) [r+1..n]
    SegmentSummary res = concatSegments(pref_[l - 1], queryRev(l, r, prob), prob);
    if (r < n_) {
        res = concatSegments(res, suff_[r + 1], prob);
    }
    return res;
}

int64_t RouteTimeWarpIndex::evalRelocateCostO1(const std::vector<int> &tour,
                                               int fromPos,
                                               int afterPos,
                                               const Problem &prob) const noexcept {
    const int64_t base = fwdCostPref_[n_];
    const int a = tour[fromPos - 1];
    const int u = tour[fromPos];
    const int p = tour[afterPos];

    int64_t rem = prob.getTravel(a, u);
    int64_t add = prob.getTravel(p, u);

    if (fromPos < n_) {
        const int b = tour[fromPos + 1];
        rem += prob.getTravel(u, b);
        add += prob.getTravel(a, b);
    }
    if (afterPos < n_) {
        const int q = tour[afterPos + 1];
        rem += prob.getTravel(p, q);
        add += prob.getTravel(u, q);
    }
    return base - rem + add;
}

int64_t RouteTimeWarpIndex::evalOrOptCostO1(const std::vector<int> &tour,
                                            int fromPos,
                                            int len,
                                            int afterPos,
                                            const Problem &prob) const noexcept {
    const int64_t base = fwdCostPref_[n_];
    const int endPos = fromPos + len - 1;
    const int a = tour[fromPos - 1];
    const int u = tour[fromPos];
    const int v = tour[endPos];
    const int p = tour[afterPos];

    int64_t rem = prob.getTravel(a, u);
    int64_t add = prob.getTravel(p, u);

    if (endPos < n_) {
        const int b = tour[endPos + 1];
        rem += prob.getTravel(v, b);
        add += prob.getTravel(a, b);
    }
    if (afterPos < n_) {
        const int q = tour[afterPos + 1];
        rem += prob.getTravel(p, q);
        add += prob.getTravel(v, q);
    }
    return base - rem + add;
}

int64_t RouteTimeWarpIndex::evalRevOrOptCostO1(const std::vector<int> &tour,
                                               int fromPos,
                                               int len,
                                               int afterPos,
                                               const Problem &prob) const noexcept {
    const int64_t base = fwdCostPref_[n_];
    const int endPos = fromPos + len - 1;
    const int a = tour[fromPos - 1];
    const int u = tour[fromPos];
    const int v = tour[endPos];
    const int p = tour[afterPos];

    // Reversing block [fromPos..endPos] swaps head/tail: new head = v, new tail = u,
    // and replaces internal forward edges with internal reversed edges (handles asymmetry!).
    int64_t rem = prob.getTravel(a, u) + (fwdCostPref_[endPos] - fwdCostPref_[fromPos]);
    int64_t add = prob.getTravel(p, v) + (revCostPref_[endPos] - revCostPref_[fromPos]);

    if (endPos < n_) {
        const int b = tour[endPos + 1];
        rem += prob.getTravel(v, b);
        add += prob.getTravel(a, b);
    }
    if (afterPos < n_) {
        const int q = tour[afterPos + 1];
        rem += prob.getTravel(p, q);
        add += prob.getTravel(u, q);
    }
    return base - rem + add;
}

int64_t RouteTimeWarpIndex::evalSwapCostO1(const std::vector<int> &tour,
                                           int i,
                                           int j,
                                           const Problem &prob) const noexcept {
    const int64_t base = fwdCostPref_[n_];
    const int a = tour[i - 1];
    const int u = tour[i];
    const int v = tour[j];

    if (j == i + 1) {
        int64_t rem = prob.getTravel(a, u) + prob.getTravel(u, v);
        int64_t add = prob.getTravel(a, v) + prob.getTravel(v, u);
        if (j < n_) {
            const int d = tour[j + 1];
            rem += prob.getTravel(v, d);
            add += prob.getTravel(u, d);
        }
        return base - rem + add;
    }

    const int b = tour[i + 1];
    const int c = tour[j - 1];
    int64_t rem = prob.getTravel(a, u) + prob.getTravel(u, b) + prob.getTravel(c, v);
    int64_t add = prob.getTravel(a, v) + prob.getTravel(v, b) + prob.getTravel(c, u);
    if (j < n_) {
        const int d = tour[j + 1];
        rem += prob.getTravel(v, d);
        add += prob.getTravel(u, d);
    }
    return base - rem + add;
}

int64_t RouteTimeWarpIndex::evalTwoOptCostO1(const std::vector<int> &tour,
                                             int l,
                                             int r,
                                             const Problem &prob) const noexcept {
    // [0..l-1] + (tour[l-1] -> tour[r]) + rev(l..r) + [if r<n: (tour[l]->tour[r+1]) + (r+1..n)]
    int64_t c = fwdCostPref_[l - 1]
              + prob.getTravel(tour[l - 1], tour[r])
              + (revCostPref_[r] - revCostPref_[l]);
    if (r < n_) {
        c += prob.getTravel(tour[l], tour[r + 1]) + (fwdCostPref_[n_] - fwdCostPref_[r + 1]);
    }
    return c;
}

// ============================================================================
// 3. GranularPreprocessor (Open-TSPTW TW Tightening + Spatio-Temporal List)
// ============================================================================

void GranularPreprocessor::build(const Problem &prob, int maxK) {
    n = prob.n;
    tightE.assign(n + 1, 0);
    tightL.assign(n + 1, 0);
    compatible.assign(static_cast<size_t>(n + 1) * (n + 1), 0);

    for (int u = 1; u <= n; ++u) {
        tightE[u] = prob.customers[u].e;
        tightL[u] = prob.customers[u].l;
    }

    // Compute average edge cost for parameter scaling
    double sumEdge = 0.0;
    int64_t edgeCnt = 0;
    for (int u = 0; u <= n; ++u) {
        for (int v = 1; v <= n; ++v) {
            if (u == v) continue;
            sumEdge += static_cast<double>(prob.getTravel(u, v));
            ++edgeCnt;
        }
    }
    avgEdgeCost = (edgeCnt > 0 && sumEdge > 0.0) ? (sumEdge / static_cast<double>(edgeCnt)) : 1.0;

    // Open-TSPTW exact Time-Window Tightening (safe even without triangle inequality)
    for (int pass = 0; pass < 8; ++pass) {
        bool changed = false;

        for (int u = 0; u <= n; ++u) {
            const int64_t su = (u == 0) ? 0 : prob.customers[u].s;
            const int64_t earliestLeaveU = tightE[u] + su;
            for (int v = 1; v <= n; ++v) {
                if (u == v) continue;
                const int64_t sv = prob.customers[v].s;
                const int64_t arr = earliestLeaveU + prob.getTravel(u, v);
                const bool ok = (std::max(arr, tightE[v]) + sv <= tightL[v]);
                compatible[static_cast<size_t>(u) * (n + 1) + v] = ok ? 1 : 0;
            }
        }

        // Tighten tightE[v] from all compatible predecessors
        for (int v = 1; v <= n; ++v) {
            int64_t minArr = kInf64;
            for (int u = 0; u <= n; ++u) {
                if (u == v || !isCompatible(u, v)) continue;
                const int64_t su = (u == 0) ? 0 : prob.customers[u].s;
                int64_t arr = tightE[u] + su + prob.getTravel(u, v);
                if (arr < minArr) minArr = arr;
            }
            if (minArr < kInf64 && minArr > tightE[v] && minArr + prob.customers[v].s <= tightL[v]) {
                tightE[v] = minArr;
                changed = true;
            }
        }

        // Tighten tightL[u] ONLY if u definitely cannot be the last visited node
        // (i.e., exists w != u whose earliest finish > u's latest start -> u must precede w).
        int64_t maxEarliestFinish = -1;
        int maxFinishNode = -1;
        int64_t secondMaxEarliestFinish = -1;
        for (int w = 1; w <= n; ++w) {
            int64_t ef = tightE[w] + prob.customers[w].s;
            if (ef > maxEarliestFinish) {
                secondMaxEarliestFinish = maxEarliestFinish;
                maxEarliestFinish = ef;
                maxFinishNode = w;
            } else if (ef > secondMaxEarliestFinish) {
                secondMaxEarliestFinish = ef;
            }
        }

        for (int u = 1; u <= n; ++u) {
            int64_t otherMaxEF = (u == maxFinishNode) ? secondMaxEarliestFinish : maxEarliestFinish;
            int64_t latestStartU = tightL[u] - prob.customers[u].s;
            if (otherMaxEF <= latestStartU) {
                // u could potentially be the final customer in an Open-TSPTW tour -> do not tighten tightL[u].
                continue;
            }
            int64_t maxFinish = -1;
            for (int v = 1; v <= n; ++v) {
                if (u == v || !isCompatible(u, v)) continue;
                int64_t candFinish = tightL[v] - prob.customers[v].s - prob.getTravel(u, v);
                if (candFinish > maxFinish) maxFinish = candFinish;
            }
            if (maxFinish >= 0 && maxFinish < tightL[u] && tightE[u] + prob.customers[u].s <= maxFinish) {
                tightL[u] = maxFinish;
                changed = true;
            }
        }

        if (!changed) break;
    }

    // Final compatibility refresh
    for (int u = 0; u <= n; ++u) {
        const int64_t su = (u == 0) ? 0 : prob.customers[u].s;
        for (int v = 1; v <= n; ++v) {
            if (u == v) continue;
            const int64_t sv = prob.customers[v].s;
            const int64_t arr = tightE[u] + su + prob.getTravel(u, v);
            compatible[static_cast<size_t>(u) * (n + 1) + v] =
                (std::max(arr, tightE[v]) + sv <= tightL[v]) ? 1 : 0;
        }
    }

    // Adaptive slack weight: tight windows emphasize time-window alignment;
    // wide windows automatically shift toward spatial distance (pure TSP geometry).
    double avgWidth = 0.0;
    for (int u = 1; u <= n; ++u) {
        avgWidth += std::max(1, prob.customers[u].l - prob.customers[u].e);
    }
    avgWidth /= std::max(1, n);
    widthRatio = avgWidth / std::max(1.0, avgEdgeCost);
    const double wSlack = 0.12 / (1.0 + 1.5 * widthRatio);

    // Build Spatio-Temporal Granular Candidate Lists
    const int kLimit = std::min(n, std::max(10, maxK));
    fwdCandidates.assign(n + 1, {});
    bwdCandidates.assign(n + 1, {});

    std::vector<std::pair<double, int>> scored;
    scored.reserve(n);

    // Forward candidates for each u in 0..n
    for (int u = 0; u <= n; ++u) {
        scored.clear();
        const int64_t su = (u == 0) ? 0 : prob.customers[u].s;
        for (int v = 1; v <= n; ++v) {
            if (u == v) continue;
            const int64_t t = prob.getTravel(u, v);
            const int64_t sv = prob.customers[v].s;
            const int64_t earliestArr = tightE[u] + su + t;
            const int64_t latestArr   = tightL[u] + t;
            const int64_t minWait     = std::max<int64_t>(0, tightE[v] - latestArr);
            const int64_t slackGap    = std::max<int64_t>(0, (tightL[v] - sv) - earliestArr);
            const int64_t viol        = std::max<int64_t>(0, earliestArr + sv - tightL[v]);

            // Compatible arcs always rank ahead of incompatible arcs,
            // while keeping a small set of near-compatible arcs for Strategic Oscillation.
            double score = static_cast<double>(t)
                         + 0.45 * static_cast<double>(minWait)
                         + wSlack * static_cast<double>(slackGap)
                         + (viol > 0 ? (1e9 + 10.0 * static_cast<double>(viol)) : 0.0);
            scored.emplace_back(score, v);
        }
        const int take = std::min<int>(kLimit, static_cast<int>(scored.size()));
        if (take < static_cast<int>(scored.size())) {
            std::nth_element(scored.begin(), scored.begin() + take, scored.end());
            scored.resize(take);
        }
        std::sort(scored.begin(), scored.end());
        fwdCandidates[u].reserve(scored.size());
        for (const auto &p : scored) {
            fwdCandidates[u].push_back(p.second);
        }
    }

    // Backward candidates for each v in 1..n (including depot 0)
    for (int v = 1; v <= n; ++v) {
        scored.clear();
        const int64_t sv = prob.customers[v].s;
        for (int u = 0; u <= n; ++u) {
            if (u == v) continue;
            const int64_t t = prob.getTravel(u, v);
            const int64_t su = (u == 0) ? 0 : prob.customers[u].s;
            const int64_t earliestArr = tightE[u] + su + t;
            const int64_t latestArr   = tightL[u] + t;
            const int64_t minWait     = std::max<int64_t>(0, tightE[v] - latestArr);
            const int64_t slackGap    = std::max<int64_t>(0, (tightL[v] - sv) - earliestArr);
            const int64_t viol        = std::max<int64_t>(0, earliestArr + sv - tightL[v]);

            double score = static_cast<double>(t)
                         + 0.45 * static_cast<double>(minWait)
                         + wSlack * static_cast<double>(slackGap)
                         + (viol > 0 ? (1e9 + 10.0 * static_cast<double>(viol)) : 0.0);
            scored.emplace_back(score, u);
        }
        const int take = std::min<int>(kLimit, static_cast<int>(scored.size()));
        if (take < static_cast<int>(scored.size())) {
            std::nth_element(scored.begin(), scored.begin() + take, scored.end());
            scored.resize(take);
        }
        std::sort(scored.begin(), scored.end());
        bwdCandidates[v].reserve(scored.size());
        for (const auto &p : scored) {
            bwdCandidates[v].push_back(p.second);
        }
    }
}

// ============================================================================
// 4. TabuMemory (Edge Tabu + Zobrist Hashing + Reactive TS + Frequency)
// ============================================================================

void TabuMemory::init(int nNodes, uint32_t seed, int minT, int maxT) {
    n = nNodes;
    minTenure = std::max(3, minT);
    maxTenure = std::max(minTenure + 2, maxT);
    currentTenure = std::clamp(static_cast<int>(std::round(2.5 * std::sqrt(static_cast<double>(n)))),
                               minTenure, maxTenure);
    lastCycleIter    = 0;
    recentCycleCount = 0;

    const size_t sz = static_cast<size_t>(n + 1) * (n + 1);
    tabuUntil.assign(sz, 0);
    edgeFreq.assign(sz, 0);
    edgeHash.resize(sz);

    uint64_t st = static_cast<uint64_t>(seed) ^ 0xA5A5A5A55A5A5A5AULL;
    for (size_t i = 0; i < sz; ++i) {
        edgeHash[i] = splitmix64(st);
    }

    visitedHashLastIter.clear();
    visitedHashLastIter.reserve(65536);
    currentHash = 0;
}

uint64_t TabuMemory::computeTourHash(const std::vector<int> &tour) const noexcept {
    uint64_t h = 0;
    for (size_t k = 1; k < tour.size(); ++k) {
        h ^= arcHash(tour[k - 1], tour[k]);
    }
    return h;
}

uint64_t TabuMemory::computeDeltaHash(uint64_t oldHash,
                                      const TabuArc *removed, int numRem,
                                      const TabuArc *added, int numAdd) const noexcept {
    uint64_t h = oldHash;
    for (int k = 0; k < numRem; ++k) {
        h ^= arcHash(removed[k].u, removed[k].v);
    }
    for (int k = 0; k < numAdd; ++k) {
        h ^= arcHash(added[k].u, added[k].v);
    }
    return h;
}

bool TabuMemory::recordMoveAndReact(const TabuMove &m,
                                    int iter,
                                    uint64_t newHash,
                                    const TabuConfig &cfg) {
    // 1. Mark removed arcs as tabu (cannot be re-inserted for `currentTenure` iters)
    for (int k = 0; k < m.numRemoved; ++k) {
        const auto &e = m.removed[k];
        if (e.u >= 0 && e.v >= 0) {
            tabuUntil[static_cast<size_t>(e.u) * (n + 1) + e.v] = iter + currentTenure;
        }
    }

    // 2. Increment long-term frequency of added arcs
    for (int k = 0; k < m.numAdded; ++k) {
        const auto &e = m.added[k];
        if (e.u >= 0 && e.v >= 0) {
            edgeFreq[static_cast<size_t>(e.u) * (n + 1) + e.v]++;
        }
    }

    currentHash = newHash;

    // 3. Reactive Tabu Search (Battiti & Tecchiolli, 1994)
    if (!cfg.useReactiveTabu) {
        return false;
    }

    bool triggerEscape = false;
    auto it = visitedHashLastIter.find(newHash);
    if (it != visitedHashLastIter.end()) {
        int cycleLen = iter - it->second;
        it->second = iter;
        if (cycleLen <= std::max(80, 4 * maxTenure)) {
            int nextT = static_cast<int>(std::ceil(static_cast<double>(currentTenure) * cfg.reactiveInc));
            if (nextT == currentTenure) nextT++;
            currentTenure = std::min(maxTenure, nextT);
            lastCycleIter = iter;
            recentCycleCount++;
            if (recentCycleCount >= cfg.cycleEscapeLimit) {
                triggerEscape = true;
                recentCycleCount = 0;
            }
        }
    } else {
        // Bound map memory on long runs
        if (visitedHashLastIter.size() > 250000) {
            visitedHashLastIter.clear();
        }
        visitedHashLastIter.emplace(newHash, iter);
        if (iter - lastCycleIter >= std::max(40, 2 * currentTenure)) {
            int nextT = static_cast<int>(std::floor(static_cast<double>(currentTenure) * cfg.reactiveDec));
            if (nextT == currentTenure && currentTenure > minTenure) nextT--;
            currentTenure = std::max(minTenure, nextT);
            lastCycleIter = iter;
            if (recentCycleCount > 0) recentCycleCount--;
        }
    }

    return triggerEscape;
}

// ============================================================================
// 5. EliteSet (Diverse Top-K Feasible Tours for Path Relinking)
// ============================================================================

int EliteSet::brokenPairsDistance(const std::vector<int> &a, const std::vector<int> &b) {
    const int n = static_cast<int>(a.size()) - 1;
    if (n <= 0 || a.size() != b.size()) return 0;

    std::vector<int> nextInB(n + 1, -1);
    for (int k = 0; k < n; ++k) {
        nextInB[b[k]] = b[k + 1];
    }
    int diff = 0;
    for (int k = 0; k < n; ++k) {
        if (nextInB[a[k]] != a[k + 1]) {
            ++diff;
        }
    }
    return diff;
}

bool EliteSet::tryInsert(const std::vector<int> &tour, int64_t cost, uint64_t hash) {
    const int n = static_cast<int>(tour.size()) - 1;
    if (n <= 0) return false;

    for (const auto &e : entries_) {
        if (e.hash == hash && e.travelCost == cost) {
            return false;
        }
    }

    const int minDiff = std::max(2, static_cast<int>(std::round(minDiffRate_ * static_cast<double>(n))));

    // If better than current global best, always accept (replacing closest duplicate if too similar)
    bool isNewGlobalBest = entries_.empty() || (cost < entries_.front().travelCost);

    int closestIdx = -1;
    int closestDist = std::numeric_limits<int>::max();
    for (int idx = 0; idx < static_cast<int>(entries_.size()); ++idx) {
        int d = brokenPairsDistance(tour, entries_[idx].tour);
        if (d < closestDist) {
            closestDist = d;
            closestIdx  = idx;
        }
    }

    if (closestDist < minDiff) {
        // Too similar to an existing elite: replace only if strictly better
        if (cost < entries_[closestIdx].travelCost) {
            entries_[closestIdx] = EliteTour{tour, cost, hash};
            std::sort(entries_.begin(), entries_.end(),
                      [](const EliteTour &x, const EliteTour &y) {
                          return x.travelCost < y.travelCost;
                      });
            return true;
        }
        return false;
    }

    if (static_cast<int>(entries_.size()) < capacity_) {
        entries_.push_back(EliteTour{tour, cost, hash});
        std::sort(entries_.begin(), entries_.end(),
                  [](const EliteTour &x, const EliteTour &y) {
                      return x.travelCost < y.travelCost;
                  });
        return true;
    }

    if (isNewGlobalBest || cost < entries_.back().travelCost) {
        entries_.back() = EliteTour{tour, cost, hash};
        std::sort(entries_.begin(), entries_.end(),
                  [](const EliteTour &x, const EliteTour &y) {
                      return x.travelCost < y.travelCost;
                  });
        return true;
    }
    return false;
}

// ============================================================================
// 6. TabuSolver Static Move Helpers
// ============================================================================

void TabuSolver::applyMoveToTour(std::vector<int> &tour, const TabuMove &m) {
    if (m.type == TabuMoveType::Relocate) {
        int from = m.i;
        int after = m.j;
        int u = tour[from];
        if (from < after) {
            for (int k = from; k < after; ++k) tour[k] = tour[k + 1];
            tour[after] = u;
        } else {
            for (int k = from; k > after + 1; --k) tour[k] = tour[k - 1];
            tour[after + 1] = u;
        }
    } else if (m.type == TabuMoveType::OrOpt2 || m.type == TabuMoveType::OrOpt3 ||
               m.type == TabuMoveType::RevOrOpt2 || m.type == TabuMoveType::RevOrOpt3) {
        const bool rev = (m.type == TabuMoveType::RevOrOpt2 || m.type == TabuMoveType::RevOrOpt3);
        const int len  = (m.type == TabuMoveType::OrOpt2 || m.type == TabuMoveType::RevOrOpt2) ? 2 : 3;
        int from = m.i;
        int after = m.j;
        int blk[3];
        for (int t = 0; t < len; ++t) {
            blk[t] = rev ? tour[from + len - 1 - t] : tour[from + t];
        }
        if (after >= from + len) {
            int shiftCnt = after - (from + len) + 1;
            for (int t = 0; t < shiftCnt; ++t) {
                tour[from + t] = tour[from + len + t];
            }
            for (int t = 0; t < len; ++t) {
                tour[after - len + 1 + t] = blk[t];
            }
        } else {
            int shiftCnt = from - (after + 1);
            for (int t = shiftCnt - 1; t >= 0; --t) {
                tour[after + 1 + len + t] = tour[after + 1 + t];
            }
            for (int t = 0; t < len; ++t) {
                tour[after + 1 + t] = blk[t];
            }
        }
    } else if (m.type == TabuMoveType::Swap) {
        std::swap(tour[m.i], tour[m.j]);
    } else if (m.type == TabuMoveType::TwoOpt) {
        std::reverse(tour.begin() + m.i, tour.begin() + m.j + 1);
    }
}

void TabuSolver::fillMoveArcs(const std::vector<int> &tour, TabuMove &m) {
    const int n = static_cast<int>(tour.size()) - 1;
    m.numRemoved = 0;
    m.numAdded   = 0;

    auto nextNode = [&](int idx) -> int {
        return (idx < n) ? tour[idx + 1] : -1;
    };

    if (m.type == TabuMoveType::Relocate) {
        int a = tour[m.i - 1];
        int u = tour[m.i];
        int b = nextNode(m.i);
        int p = tour[m.j];
        int q = nextNode(m.j);

        pushArc(m.removed, m.numRemoved, a, u);
        pushArc(m.removed, m.numRemoved, u, b);
        pushArc(m.removed, m.numRemoved, p, q);

        pushArc(m.added, m.numAdded, a, b);
        pushArc(m.added, m.numAdded, p, u);
        pushArc(m.added, m.numAdded, u, q);
    } else if (m.type == TabuMoveType::OrOpt2 || m.type == TabuMoveType::OrOpt3 ||
               m.type == TabuMoveType::RevOrOpt2 || m.type == TabuMoveType::RevOrOpt3) {
        const bool rev = (m.type == TabuMoveType::RevOrOpt2 || m.type == TabuMoveType::RevOrOpt3);
        const int len  = (m.type == TabuMoveType::OrOpt2 || m.type == TabuMoveType::RevOrOpt2) ? 2 : 3;
        int a = tour[m.i - 1];
        int u = tour[m.i];
        int v = tour[m.i + len - 1];
        int b = nextNode(m.i + len - 1);
        int p = tour[m.j];
        int q = nextNode(m.j);

        pushArc(m.removed, m.numRemoved, a, u);
        pushArc(m.removed, m.numRemoved, v, b);
        pushArc(m.removed, m.numRemoved, p, q);

        pushArc(m.added, m.numAdded, a, b);
        pushArc(m.added, m.numAdded, p, rev ? v : u);
        pushArc(m.added, m.numAdded, rev ? u : v, q);
    } else if (m.type == TabuMoveType::Swap) {
        int i = m.i, j = m.j;
        int a = tour[i - 1];
        int u = tour[i];
        int v = tour[j];
        int d = nextNode(j);
        if (j == i + 1) {
            pushArc(m.removed, m.numRemoved, a, u);
            pushArc(m.removed, m.numRemoved, u, v);
            pushArc(m.removed, m.numRemoved, v, d);

            pushArc(m.added, m.numAdded, a, v);
            pushArc(m.added, m.numAdded, v, u);
            pushArc(m.added, m.numAdded, u, d);
        } else {
            int b = tour[i + 1];
            int c = tour[j - 1];
            pushArc(m.removed, m.numRemoved, a, u);
            pushArc(m.removed, m.numRemoved, u, b);
            pushArc(m.removed, m.numRemoved, c, v);
            pushArc(m.removed, m.numRemoved, v, d);

            pushArc(m.added, m.numAdded, a, v);
            pushArc(m.added, m.numAdded, v, b);
            pushArc(m.added, m.numAdded, c, u);
            pushArc(m.added, m.numAdded, u, d);
        }
    } else if (m.type == TabuMoveType::TwoOpt) {
        int l = m.i, r = m.j;
        int a = tour[l - 1];
        int u = tour[l];
        int v = tour[r];
        int d = nextNode(r);

        pushArc(m.removed, m.numRemoved, a, u);
        pushArc(m.removed, m.numRemoved, v, d);
        if (l + 1 <= r) {
            pushArc(m.removed, m.numRemoved, u, tour[l + 1]);
            pushArc(m.removed, m.numRemoved, tour[r - 1], v);
        }

        pushArc(m.added, m.numAdded, a, v);
        pushArc(m.added, m.numAdded, u, d);
        if (l + 1 <= r) {
            pushArc(m.added, m.numAdded, v, tour[r - 1]);
            pushArc(m.added, m.numAdded, tour[l + 1], u);
        }
    }
}

// ============================================================================
// 7. TabuSolver Core Implementation
// ============================================================================

TabuSolver::TabuSolver(const Problem &prob, const TabuConfig &cfg, std::string logFilePath)
    : prob_(prob),
      cfg_(cfg),
      logFilePath_(std::move(logFilePath)),
      rng_(cfg.seed) {
    elite_.configure(cfg_.eliteCapacity, cfg_.minEliteDiffRate);
}

void TabuSolver::syncPositions() noexcept {
    for (int k = 0; k <= prob_.n; ++k) {
        pos_[tour_[k]] = k;
    }
}

std::vector<int> TabuSolver::buildWindowedInsertionTour(int orderMode, bool softScore) {
    const int n = prob_.n;
    std::vector<int> insOrder(n);
    std::iota(insOrder.begin(), insOrder.end(), 1);

    if (orderMode == 0) {
        std::sort(insOrder.begin(), insOrder.end(), [&](int a, int b) {
            return prob_.customers[a].l < prob_.customers[b].l;
        });
    } else if (orderMode == 1) {
        std::sort(insOrder.begin(), insOrder.end(), [&](int a, int b) {
            return (prob_.customers[a].e + prob_.customers[a].l) <
                   (prob_.customers[b].e + prob_.customers[b].l);
        });
    } else {
        // Perturbed deadline order scaled to problem's average window width
        double avgWidth = 0.0;
        for (int u = 1; u <= n; ++u) {
            avgWidth += std::max(10, prob_.customers[u].l - prob_.customers[u].e);
        }
        avgWidth /= std::max(1, n);
        const double jitterAmp = std::clamp(0.35 * avgWidth, 40.0, 450.0);
        std::uniform_real_distribution<double> noise(-jitterAmp, jitterAmp);

        std::vector<std::pair<double, int>> noisy;
        noisy.reserve(n);
        for (int u = 1; u <= n; ++u) {
            double base = (orderMode % 2 == 0)
                        ? static_cast<double>(prob_.customers[u].l)
                        : 0.5 * static_cast<double>(prob_.customers[u].e + prob_.customers[u].l);
            noisy.emplace_back(base + noise(rng_), u);
        }
        std::sort(noisy.begin(), noisy.end());
        for (int k = 0; k < n; ++k) insOrder[k] = noisy[k].second;
    }

    std::vector<int> partial;
    partial.reserve(n + 1);
    partial.push_back(0);

    std::vector<int64_t> pFin;
    pFin.reserve(n + 1);
    pFin.push_back(0);

    const int windowBack = (n <= 200) ? n : 110;
    const int64_t softWeight = 14;

    for (int u : insOrder) {
        const int sz = static_cast<int>(partial.size());
        const int startPos = std::max(1, sz - windowBack);
        int bestPos = sz;
        int64_t bestAddTW = kInf64;
        int64_t bestDeltaCost = kInf64;
        int64_t bestCombined = kInf64;

        const auto &cu = prob_.customers[u];

        for (int pos = startPos; pos <= sz; ++pos) {
            const int prevNode = partial[pos - 1];
            int64_t dCost = prob_.getTravel(prevNode, u);
            if (pos < sz) {
                int nxtNode = partial[pos];
                dCost += prob_.getTravel(u, nxtNode) - prob_.getTravel(prevNode, nxtNode);
            }

            if (softScore && dCost >= bestCombined) continue;

            int64_t curF = pFin[pos - 1];
            int64_t addTW = 0;

            int64_t arrU = curF + prob_.getTravel(prevNode, u);
            int64_t finU = std::max<int64_t>(arrU, cu.e) + cu.s;
            if (finU > cu.l) {
                addTW += finU - cu.l;
                finU = cu.l;
            }
            curF = finU;
            int prev = u;

            for (int k = pos; k < sz; ++k) {
                int v = partial[k];
                const auto &cv = prob_.customers[v];
                int64_t arrV = curF + prob_.getTravel(prev, v);
                int64_t finV = std::max<int64_t>(arrV, cv.e) + cv.s;
                if (finV > cv.l) {
                    addTW += finV - cv.l;
                    finV = cv.l;
                }
                if (!softScore && addTW > bestAddTW) break;
                if (softScore && (dCost + softWeight * addTW >= bestCombined)) break;
                if (finV == pFin[k]) break;
                curF = finV;
                prev = v;
            }

            if (softScore) {
                int64_t comb = dCost + softWeight * addTW;
                if (comb < bestCombined || (comb == bestCombined && addTW < bestAddTW)) {
                    bestCombined = comb;
                    bestAddTW = addTW;
                    bestDeltaCost = dCost;
                    bestPos = pos;
                }
            } else {
                if (addTW < bestAddTW || (addTW == bestAddTW && dCost < bestDeltaCost)) {
                    bestAddTW = addTW;
                    bestDeltaCost = dCost;
                    bestPos = pos;
                }
            }
        }

        partial.insert(partial.begin() + bestPos, u);
        pFin.resize(partial.size());
        int64_t curF = pFin[bestPos - 1];
        for (int k = bestPos; k < static_cast<int>(partial.size()); ++k) {
            int v = partial[k];
            const auto &cv = prob_.customers[v];
            int64_t arr = curF + prob_.getTravel(partial[k - 1], v);
            int64_t fin = std::max<int64_t>(arr, cv.e) + cv.s;
            curF = std::min<int64_t>(fin, cv.l);
            pFin[k] = curF;
        }
    }
    return partial;
}

void TabuSolver::buildInitialTour(const Timer & /*timer*/) {
    const int n = prob_.n;
    std::vector<int> bestStart(n + 1, 0);
    int64_t bestTW   = kInf64;
    int64_t bestCost = kInf64;

    auto consider = [&](const std::vector<int> &cand) {
        SegmentSummary s = evaluateTourTimeWarpLinear(cand, prob_);
        if (s.timeWarp < bestTW || (s.timeWarp == bestTW && s.cost < bestCost)) {
            bestTW    = s.timeWarp;
            bestCost  = s.cost;
            bestStart = cand;
        }
    };

    // 1. Four deterministic time-window orderings (EDD, Release, Midpoint, LatestStart)
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 1);
    std::vector<int> cand(n + 1, 0);

    for (int mode = 0; mode < 4; ++mode) {
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            const auto &ca = prob_.customers[a];
            const auto &cb = prob_.customers[b];
            if (mode == 0) return ca.l < cb.l;
            if (mode == 1) return ca.e < cb.e;
            if (mode == 2) return (ca.e + ca.l) < (cb.e + cb.l);
            return (ca.l - ca.s) < (cb.l - cb.s);
        });
        for (int k = 1; k <= n; ++k) cand[k] = order[k - 1];
        consider(cand);
    }

    // 2. Fast Multi-Start Greedy Spatio-Temporal Nearest Neighbor with Urgent-Node Lookahead
    // (independent of heuristic.cpp; scans unvisited nodes with O(1) top-urgent feasibility check).
    Timer initTimer;
    const double initBudget = std::clamp(0.05 * cfg_.timeLimitSec, 0.015, 0.25);
    std::vector<uint8_t> visited(n + 1, 0);

    std::vector<int> byLatestStart(n);
    std::iota(byLatestStart.begin(), byLatestStart.end(), 1);
    std::sort(byLatestStart.begin(), byLatestStart.end(), [&](int a, int b) {
        return (prob_.customers[a].l - prob_.customers[a].s) <
               (prob_.customers[b].l - prob_.customers[b].s);
    });

    const double presetWDist[6] = {1.0, 1.0, 1.0, 1.0, 0.8, 1.0};
    const double presetWWait[6] = {0.2, 0.5, 0.0, 0.8, 0.4, 0.1};
    const double presetWUrg[6]  = {0.0, 0.02, 0.06, 0.15, 0.35, 0.0};

    int maxStarts = (n <= 100) ? 18 : ((n <= 500) ? 12 : 10);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    int urgTop[12];

    for (int st = 0; st < maxStarts; ++st) {
        if (st >= 4 && initTimer.elapsedSeconds() >= initBudget) break;

        std::fill(visited.begin(), visited.end(), 0);
        cand[0] = 0;
        visited[0] = 1;
        int curr = 0;
        int64_t currFinish = 0;
        int urgPtr = 0;

        const double wDist = (st < 6) ? presetWDist[st] : (0.6 + 1.0 * u01(rng_));
        const double wWait = (st < 6) ? presetWWait[st] : (0.0 + 0.9 * u01(rng_));
        const double wUrg  = (st < 6) ? presetWUrg[st]  : (0.25 * u01(rng_));
        const int rclSize  = (st < 6) ? 1 : (2 + static_cast<int>(st % 3));
        const int lookK    = (st == 5) ? 12 : 6;

        for (int step = 1; step <= n; ++step) {
            while (urgPtr < n && visited[byLatestStart[urgPtr]]) ++urgPtr;
            int urgCnt = 0;
            for (int p = urgPtr; p < n && urgCnt < lookK; ++p) {
                int u = byLatestStart[p];
                if (!visited[u]) urgTop[urgCnt++] = u;
            }

            struct CandChoice {
                double score;
                int node;
            };
            CandChoice topK[5];
            int topCnt = 0;

            for (int v = 1; v <= n; ++v) {
                if (visited[v]) continue;
                const auto &cv = prob_.customers[v];
                const int64_t t = prob_.getTravel(curr, v);
                const int64_t arr = currFinish + t;
                const int64_t wait = std::max<int64_t>(0, static_cast<int64_t>(cv.e) - arr);
                const int64_t start = arr + wait;
                const int64_t fin = start + cv.s;
                const int64_t warp = std::max<int64_t>(0, fin - static_cast<int64_t>(cv.l));

                // Urgent-node lookahead: count how many of the most urgent remaining
                // customers become unreachable directly from v after finishing v.
                int killedUrg = 0;
                if (warp == 0) {
                    for (int uIdx = 0; uIdx < urgCnt; ++uIdx) {
                        int u = urgTop[uIdx];
                        if (u == v) continue;
                        const auto &cu = prob_.customers[u];
                        if (fin + prob_.getTravel(v, u) + cu.s > cu.l) {
                            ++killedUrg;
                        }
                    }
                }

                double sc = wDist * static_cast<double>(t)
                          + wWait * static_cast<double>(wait)
                          + wUrg  * static_cast<double>(std::max<int64_t>(0, cv.l - start))
                          + (killedUrg > 0 ? (1e8 * static_cast<double>(killedUrg)) : 0.0)
                          + (warp > 0 ? (1e11 + 1e5 * static_cast<double>(warp)) : 0.0);

                if (topCnt < rclSize) {
                    topK[topCnt++] = {sc, v};
                    int idx = topCnt - 1;
                    while (idx > 0 && topK[idx].score < topK[idx - 1].score) {
                        std::swap(topK[idx], topK[idx - 1]);
                        --idx;
                    }
                } else if (sc < topK[topCnt - 1].score) {
                    topK[topCnt - 1] = {sc, v};
                    int idx = topCnt - 1;
                    while (idx > 0 && topK[idx].score < topK[idx - 1].score) {
                        std::swap(topK[idx], topK[idx - 1]);
                        --idx;
                    }
                }
            }

            int pickIdx = (topCnt <= 1) ? 0 : static_cast<int>(rng_() % static_cast<uint32_t>(topCnt));
            int nxt = topK[pickIdx].node;
            cand[step] = nxt;
            visited[nxt] = 1;
            const auto &cn = prob_.customers[nxt];
            int64_t arr = currFinish + prob_.getTravel(curr, nxt);
            int64_t fin = std::max<int64_t>(arr, cn.e) + cn.s;
            currFinish = std::min<int64_t>(fin, cn.l);
            curr = nxt;
        }
        consider(cand);
    }

    // 3. Fast Windowed EDF Minimum-TimeWarp Insertion:
    // Combines strict lexicographic (TW, cost) trials (ideal for tight/med) with
    // soft combined (dCost + 14 * addTW) trials (prevents +30,000 zigzag detours on wide!).
    if (bestTW > 0 || n >= 100) {
        const int insTrials = (n <= 250) ? 4 : 4;
        for (int tr = 0; tr < insTrials; ++tr) {
            if (tr >= 2 && initTimer.elapsedSeconds() >= initBudget * 1.8) break;
            const bool useSoft = (tr == 1 || tr == 3);
            const int mode = (tr == 0) ? 0 : ((tr == 1) ? 0 : ((tr == 2) ? 1 : 2));
            consider(buildWindowedInsertionTour(mode, useSoft));
        }
    }

    tour_ = std::move(bestStart);
    pos_.resize(n + 1);
    syncPositions();
}

int64_t TabuSolver::evalMoveTimeWarpLowerBoundO1(const TabuMove &cand) const noexcept {
    // Lossless O(1) lower bound on total Time-Warp of the resulting tour.
    // For any newly created arc (x -> y) with distinct target nodes y, the vehicle cannot
    // finish x before e_x + s_x, so local warp at y is >= max(0, e_x + s_x + t(x,y) + s_y - l_y).
    // Furthermore, when an unmodified prefix `pref[k]` precedes x, we use the exact prefix finish!
    const int n = prob_.n;
    auto arcWarpLB = [&](int x, int y) noexcept -> int64_t {
        if (x < 0 || y <= 0) return 0;
        const int64_t ex = (x == 0) ? 0 : static_cast<int64_t>(prob_.customers[x].e) + prob_.customers[x].s;
        const auto &cy = prob_.customers[y];
        const int64_t fin = ex + prob_.getTravel(x, y) + cy.s;
        return (fin > cy.l) ? (fin - cy.l) : 0;
    };

    if (cand.type == TabuMoveType::Relocate) {
        const int i = cand.i, j = cand.j;
        const int a = tour_[i - 1], u = tour_[i], p = tour_[j];
        const int b = (i < n) ? tour_[i + 1] : -1;
        const int q = (j < n) ? tour_[j + 1] : -1;
        int64_t lb = arcWarpLB(a, b) + arcWarpLB(p, u) + arcWarpLB(u, q);
        if (j < i - 1) {
            // Prefix [0..j] is untouched!
            const auto &pf = twIndex_.prefix(j);
            const int64_t prefFin = pf.earliest + pf.duration - pf.timeWarp;
            const auto &cu = prob_.customers[u];
            const int64_t uFin = std::max<int64_t>(prefFin + prob_.getTravel(p, u), cu.e) + cu.s;
            const int64_t exactU = (uFin > cu.l) ? (uFin - cu.l) : 0;
            lb = std::max(lb, pf.timeWarp + exactU + arcWarpLB(u, q) + arcWarpLB(a, b));
        }
        return lb;
    }
    if (cand.type == TabuMoveType::OrOpt2 || cand.type == TabuMoveType::OrOpt3 ||
        cand.type == TabuMoveType::RevOrOpt2 || cand.type == TabuMoveType::RevOrOpt3) {
        const bool rev = (cand.type == TabuMoveType::RevOrOpt2 || cand.type == TabuMoveType::RevOrOpt3);
        const int len  = (cand.type == TabuMoveType::OrOpt2 || cand.type == TabuMoveType::RevOrOpt2) ? 2 : 3;
        const int i = cand.i, j = cand.j;
        const int a = tour_[i - 1], u = tour_[i], v = tour_[i + len - 1], p = tour_[j];
        const int b = (i + len <= n) ? tour_[i + len] : -1;
        const int q = (j < n) ? tour_[j + 1] : -1;
        return arcWarpLB(a, b) + arcWarpLB(p, rev ? v : u) + arcWarpLB(rev ? u : v, q);
    }
    if (cand.type == TabuMoveType::Swap) {
        const int i = cand.i, j = cand.j;
        const int a = tour_[i - 1], u = tour_[i], v = tour_[j];
        const int d = (j < n) ? tour_[j + 1] : -1;
        if (j == i + 1) {
            return arcWarpLB(a, v) + arcWarpLB(v, u) + arcWarpLB(u, d);
        }
        const int b = tour_[i + 1], c = tour_[j - 1];
        return arcWarpLB(a, v) + arcWarpLB(v, b) + arcWarpLB(c, u) + arcWarpLB(u, d);
    }
    if (cand.type == TabuMoveType::TwoOpt) {
        const int l = cand.i, r = cand.j;
        const int a = tour_[l - 1], u = tour_[l], v = tour_[r];
        const int d = (r < n) ? tour_[r + 1] : -1;
        int64_t lb = arcWarpLB(a, v) + arcWarpLB(u, d);
        if (l + 1 <= r) {
            lb += arcWarpLB(v, tour_[r - 1]);
            if (l + 1 < r) lb += arcWarpLB(tour_[l + 1], u);
        }
        return lb;
    }
    return 0;
}

bool TabuSolver::evaluateCandidateMove(TabuMove &cand,
                                       int iter,
                                       double currPenObj,
                                       double bestAllowedScore,
                                       bool hasAllowedMove) noexcept {
    // Lossless O(1) combined (Cost + alpha * TimeWarp) lower-bound pruning BEFORE Segment Tree!
    if (cfg_.useTimeWarpO1 && hasAllowedMove) {
        int64_t lbCost = 0;
        switch (cand.type) {
            case TabuMoveType::Relocate:
                lbCost = twIndex_.evalRelocateCostO1(tour_, cand.i, cand.j, prob_);
                break;
            case TabuMoveType::OrOpt2:
                lbCost = twIndex_.evalOrOptCostO1(tour_, cand.i, 2, cand.j, prob_);
                break;
            case TabuMoveType::OrOpt3:
                lbCost = twIndex_.evalOrOptCostO1(tour_, cand.i, 3, cand.j, prob_);
                break;
            case TabuMoveType::RevOrOpt2:
                lbCost = twIndex_.evalRevOrOptCostO1(tour_, cand.i, 2, cand.j, prob_);
                break;
            case TabuMoveType::RevOrOpt3:
                lbCost = twIndex_.evalRevOrOptCostO1(tour_, cand.i, 3, cand.j, prob_);
                break;
            case TabuMoveType::Swap:
                lbCost = twIndex_.evalSwapCostO1(tour_, cand.i, cand.j, prob_);
                break;
            case TabuMoveType::TwoOpt:
                lbCost = twIndex_.evalTwoOptCostO1(tour_, cand.i, cand.j, prob_);
                break;
            default:
                return false;
        }
        const int64_t lbTW = evalMoveTimeWarpLowerBoundO1(cand);
        const double lbPenObj = static_cast<double>(lbCost) + alpha_ * static_cast<double>(lbTW);
        if (hasFeasible_) {
            const bool canAspireFeas = (lbTW == 0) && (lbCost < bestFeasCost_);
            if (!canAspireFeas && lbPenObj >= bestAllowedScore) {
                return false;
            }
        } else {
            // Phase 1: prune if guaranteed worse than current bestAllowed TW and cannot aspire
            if (lbTW > bestMinTW_ && lbPenObj >= bestAllowedScore) {
                return false;
            }
        }
    }

    SegmentSummary res;
    if (cfg_.useTimeWarpO1) {
        switch (cand.type) {
            case TabuMoveType::Relocate:
                res = twIndex_.evalRelocate(cand.i, cand.j, prob_);
                break;
            case TabuMoveType::OrOpt2:
                res = twIndex_.evalOrOpt(cand.i, 2, cand.j, prob_);
                break;
            case TabuMoveType::OrOpt3:
                res = twIndex_.evalOrOpt(cand.i, 3, cand.j, prob_);
                break;
            case TabuMoveType::RevOrOpt2:
                res = twIndex_.evalRevOrOpt(cand.i, 2, cand.j, prob_);
                break;
            case TabuMoveType::RevOrOpt3:
                res = twIndex_.evalRevOrOpt(cand.i, 3, cand.j, prob_);
                break;
            case TabuMoveType::Swap:
                res = twIndex_.evalSwap(cand.i, cand.j, prob_);
                break;
            case TabuMoveType::TwoOpt:
                res = twIndex_.evalTwoOpt(cand.i, cand.j, prob_);
                break;
            default:
                return false;
        }
    } else {
        // Naive O(N) CBLS evaluation path (used for V1 ablation)
        scratchTour_ = tour_;
        applyMoveToTour(scratchTour_, cand);
        res = evaluateTourTimeWarpLinear(scratchTour_, prob_);
    }

    cand.newCost = res.cost;
    cand.newTW   = res.timeWarp;
    cand.penObj  = static_cast<double>(res.cost) + alpha_ * static_cast<double>(res.timeWarp);

    // Aspiration Criterion
    bool asp = false;
    if (cand.newTW == 0) {
        if (!hasFeasible_ || cand.newCost < bestFeasCost_) {
            asp = true;
        }
    } else if (!hasFeasible_) {
        if (cand.newTW < bestMinTW_ || (cand.newTW == bestMinTW_ && cand.newCost < bestInfeasCost_)) {
            asp = true;
        }
    }
    cand.isAspiration = asp;

    // Second lossless prune BEFORE fillMoveArcs / Tabu / Freq lookups
    if (hasFeasible_ && hasAllowedMove && !asp && cand.penObj >= bestAllowedScore) {
        return false;
    }

    fillMoveArcs(tour_, cand);

    // Check Edge-Based Tabu status
    bool tabu = false;
    for (int k = 0; k < cand.numAdded; ++k) {
        const auto &e = cand.added[k];
        if (mem_.isArcTabu(e.u, e.v, iter)) {
            tabu = true;
            break;
        }
    }
    cand.isTabu = tabu;

    // Objective score (with Long-Term Frequency Diversification on non-improving moves)
    double score = cand.penObj;
    if (cfg_.useDiversification && !asp && cand.penObj >= currPenObj - 1e-9 && iter > 0) {
        double freqSum = 0.0;
        for (int k = 0; k < cand.numAdded; ++k) {
            freqSum += static_cast<double>(mem_.arcFreq(cand.added[k].u, cand.added[k].v));
        }
        double avgFreqRate = freqSum / (std::max(1, cand.numAdded) * static_cast<double>(iter));
        score += cfg_.divLambda * std::sqrt(static_cast<double>(prob_.n))
               * prep_.avgEdgeCost * avgFreqRate;
    }
    cand.evalScore = score;
    return true;
}

TabuMove TabuSolver::selectBestMove(int iter, int activeK, int nbFilter, const Timer &timer) {
    const int n = prob_.n;
    const SegmentSummary &currSum = twIndex_.fullSummary();
    const double currPenObj = static_cast<double>(currSum.cost)
                            + alpha_ * static_cast<double>(currSum.timeWarp);

    TabuMove bestAllowed;
    bestAllowed.evalScore = kInfD;

    TabuMove bestTabuFallback;
    bestTabuFallback.evalScore = kInfD;

    auto considerMove = [&](TabuMove &cand) {
        if (!evaluateCandidateMove(cand, iter, currPenObj, bestAllowed.evalScore,
                                   bestAllowed.type != TabuMoveType::None)) {
            return;
        }

        auto isBetter = [&](const TabuMove &a, const TabuMove &b) -> bool {
            if (b.type == TabuMoveType::None) return true;
            if (a.isAspiration != b.isAspiration) return a.isAspiration;
            if (a.isAspiration && b.isAspiration) {
                if (a.newTW != b.newTW) return a.newTW < b.newTW;
                return a.newCost < b.newCost;
            }
            return a.evalScore < b.evalScore;
        };

        if (!cand.isTabu || cand.isAspiration) {
            if (isBetter(cand, bestAllowed)) {
                bestAllowed = cand;
            }
        } else {
            if (isBetter(cand, bestTabuFallback)) {
                bestTabuFallback = cand;
            }
        }
    };

    const bool useGran = cfg_.useGranularSearch && (n > activeK);
    const bool allowFirstImprove = useGran && (n > 60);

    // Phase-1 Fast Feasibility Descent: when no feasible tour is known yet on large instances
    // (and not widened), focus 100% of CPU on slim Relocate + 2-opt (K <= 16).
    const bool slimPhase1 = !hasFeasible_ && useGran && (n >= 200) && (activeK <= cfg_.candidateK);
    const int effK  = slimPhase1 ? std::min(activeK, 16) : activeK;
    const int orK   = std::max(10, effK / 2);
    const int swapK = std::max(10, effK / 2);

    // Neighborhood selection mask (nbFilter == -1 means Union mode; 0..4 selects 1 specific move)
    const bool doReloc    = (nbFilter < 0 || nbFilter == 0);
    const bool doTwoOpt   = (nbFilter < 0 || nbFilter == 1);
    const bool doOrOpt    = cfg_.useOrOptAndSwap &&
                            ((nbFilter == 2) || (nbFilter < 0 && (!slimPhase1 || ((iter & 7) == 0))));
    const bool doRevOrOpt = cfg_.useRevOrOpt &&
                            ((nbFilter == 3) || (nbFilter < 0 && !slimPhase1));
    const bool doSwap     = cfg_.useOrOptAndSwap &&
                            ((nbFilter == 4) || (nbFilter < 0 && (!slimPhase1 || ((iter & 7) == 0))));

    for (int step = 0; step < n; ++step) {
        if ((step & 63) == 0 && timer.isTimeUp(cfg_.timeLimitSec)) break;
        const int i = 1 + ((scanCursor_ + step) % n);

        // 1. Relocate (1-shift) anchored at i
        if (doReloc) {
            if (!useGran) {
                for (int j = 0; j <= n; ++j) {
                    if (j == i || j == i - 1) continue;
                    TabuMove m;
                    m.type = TabuMoveType::Relocate;
                    m.i = i;
                    m.j = j;
                    considerMove(m);
                }
            } else {
                const int u = tour_[i];
                ++stampVal_;
                auto tryAfter = [&](int j) {
                    if (j < 0 || j > n || j == i || j == i - 1) return;
                    if (stamp_[j] == stampVal_) return;
                    stamp_[j] = stampVal_;
                    TabuMove m;
                    m.type = TabuMoveType::Relocate;
                    m.i = i;
                    m.j = j;
                    considerMove(m);
                };

                tryAfter(i - 2);
                tryAfter(i + 1);
                if (prep_.isCompatible(0, u)) tryAfter(0);

                const auto &bwd = prep_.bwdCandidates[u];
                const int limB = std::min<int>(effK, static_cast<int>(bwd.size()));
                for (int idx = 0; idx < limB; ++idx) {
                    tryAfter(pos_[bwd[idx]]);
                }

                const auto &fwd = prep_.fwdCandidates[u];
                const int limF = std::min<int>(effK, static_cast<int>(fwd.size()));
                for (int idx = 0; idx < limF; ++idx) {
                    tryAfter(pos_[fwd[idx]] - 1);
                }
            }
        }

        // 2. 2-opt (Segment Reversal, supports asymmetric matrix) anchored at l = i
        if (doTwoOpt && i < n) {
            if (!useGran) {
                for (int r = i + 1; r <= n; ++r) {
                    TabuMove m;
                    m.type = TabuMoveType::TwoOpt;
                    m.i = i;
                    m.j = r;
                    considerMove(m);
                }
            } else {
                const int prevU = tour_[i - 1];
                const auto &fwd = prep_.fwdCandidates[prevU];
                const int limF = std::min<int>(effK, static_cast<int>(fwd.size()));
                ++stampVal_;
                for (int idx = 0; idx < limF; ++idx) {
                    int r = pos_[fwd[idx]];
                    if (r <= i || r > n || stamp_[r] == stampVal_) continue;
                    stamp_[r] = stampVal_;
                    TabuMove m;
                    m.type = TabuMoveType::TwoOpt;
                    m.i = i;
                    m.j = r;
                    considerMove(m);
                }
            }
        }

        // 3. Swap (2-exchange) anchored at i
        if (doSwap && i < n) {
            if (!useGran) {
                for (int j = i + 1; j <= n; ++j) {
                    TabuMove m;
                    m.type = TabuMoveType::Swap;
                    m.i = i;
                    m.j = j;
                    considerMove(m);
                }
            } else {
                const int prevU = tour_[i - 1];
                const auto &fwd = prep_.fwdCandidates[prevU];
                const int limF = std::min<int>(swapK, static_cast<int>(fwd.size()));
                ++stampVal_;

                auto trySwap = [&](int j) {
                    if (j <= i || j > n || stamp_[j] == stampVal_) return;
                    stamp_[j] = stampVal_;
                    TabuMove m;
                    m.type = TabuMoveType::Swap;
                    m.i = i;
                    m.j = j;
                    considerMove(m);
                };

                trySwap(i + 1);
                for (int idx = 0; idx < limF; ++idx) {
                    trySwap(pos_[fwd[idx]]);
                }
                const auto &bwd = prep_.bwdCandidates[tour_[i + 1]];
                const int limB = std::min<int>(swapK, static_cast<int>(bwd.size()));
                for (int idx = 0; idx < limB; ++idx) {
                    if (bwd[idx] != 0) trySwap(pos_[bwd[idx]]);
                }
            }
        }

        // 4. Or-opt (block lengths 2 and 3, forward) anchored at i
        if (doOrOpt) {
            for (int len : {2, 3}) {
                if (i + len - 1 > n) continue;
                if (!useGran) {
                    for (int j = 0; j <= n; ++j) {
                        if (j >= i - 1 && j <= i + len - 1) continue;
                        TabuMove m;
                        m.type = (len == 2) ? TabuMoveType::OrOpt2 : TabuMoveType::OrOpt3;
                        m.i = i;
                        m.j = j;
                        considerMove(m);
                    }
                } else {
                    const int head = tour_[i];
                    const int tail = tour_[i + len - 1];
                    ++stampVal_;
                    auto tryAfter = [&](int j) {
                        if (j < 0 || j > n) return;
                        if (j >= i - 1 && j <= i + len - 1) return;
                        if (stamp_[j] == stampVal_) return;
                        stamp_[j] = stampVal_;
                        TabuMove m;
                        m.type = (len == 2) ? TabuMoveType::OrOpt2 : TabuMoveType::OrOpt3;
                        m.i = i;
                        m.j = j;
                        considerMove(m);
                    };

                    tryAfter(i - 2);
                    tryAfter(i + len);

                    const auto &bwd = prep_.bwdCandidates[head];
                    const int limB = std::min<int>(orK, static_cast<int>(bwd.size()));
                    for (int idx = 0; idx < limB; ++idx) {
                        tryAfter(pos_[bwd[idx]]);
                    }

                    const auto &fwd = prep_.fwdCandidates[tail];
                    const int limF = std::min<int>(orK, static_cast<int>(fwd.size()));
                    for (int idx = 0; idx < limF; ++idx) {
                        tryAfter(pos_[fwd[idx]] - 1);
                    }
                }
            }
        }

        // 5. Reversed Or-opt (block lengths 2 and 3, inverted on insertion — missing 3-opt case!)
        if (doRevOrOpt) {
            for (int len : {2, 3}) {
                if (i + len - 1 > n) continue;
                if (!useGran) {
                    for (int j = 0; j <= n; ++j) {
                        if (j >= i - 1 && j <= i + len - 1) continue;
                        TabuMove m;
                        m.type = (len == 2) ? TabuMoveType::RevOrOpt2 : TabuMoveType::RevOrOpt3;
                        m.i = i;
                        m.j = j;
                        considerMove(m);
                    }
                } else {
                    // When reversed, new head is tail=tour[i+len-1], new tail is head=tour[i]
                    const int newHead = tour_[i + len - 1];
                    const int newTail = tour_[i];
                    ++stampVal_;
                    auto tryAfter = [&](int j) {
                        if (j < 0 || j > n) return;
                        if (j >= i - 1 && j <= i + len - 1) return;
                        if (stamp_[j] == stampVal_) return;
                        stamp_[j] = stampVal_;
                        TabuMove m;
                        m.type = (len == 2) ? TabuMoveType::RevOrOpt2 : TabuMoveType::RevOrOpt3;
                        m.i = i;
                        m.j = j;
                        considerMove(m);
                    };

                    tryAfter(i - 2);
                    tryAfter(i + len);

                    const auto &bwd = prep_.bwdCandidates[newHead];
                    const int limB = std::min<int>(orK, static_cast<int>(bwd.size()));
                    for (int idx = 0; idx < limB; ++idx) {
                        tryAfter(pos_[bwd[idx]]);
                    }

                    const auto &fwd = prep_.fwdCandidates[newTail];
                    const int limF = std::min<int>(orK, static_cast<int>(fwd.size()));
                    for (int idx = 0; idx < limF; ++idx) {
                        tryAfter(pos_[fwd[idx]] - 1);
                    }
                }
            }
        }

        // Best-of-Node First-Improvement exit for large Granular Tabu Search
        if (allowFirstImprove && bestAllowed.type != TabuMoveType::None) {
            bool strictImprove = bestAllowed.isAspiration || (bestAllowed.penObj < currPenObj - 1e-6);
            if (strictImprove) {
                scanCursor_ = (scanCursor_ + step + 1) % n;
                return bestAllowed;
            }
        }
    }

    scanCursor_ = (scanCursor_ + 1) % n;
    return (bestAllowed.type != TabuMoveType::None) ? bestAllowed : bestTabuFallback;
}

bool TabuSolver::tryEjectionChain(int iter, const Timer &timer) {
    const int n = prob_.n;
    if (n < 4 || timer.isTimeUp(cfg_.timeLimitSec)) return false;

    // Pick top-12 high-detour customers as ejection triggers
    std::vector<std::pair<int64_t, int>> detours;
    detours.reserve(n);
    for (int i = 1; i <= n; ++i) {
        int a = tour_[i - 1];
        int u = tour_[i];
        int64_t det = prob_.getTravel(a, u);
        if (i < n) {
            int b = tour_[i + 1];
            det += prob_.getTravel(u, b) - prob_.getTravel(a, b);
        }
        detours.emplace_back(det, i);
    }
    const int topM = std::min(12, n);
    std::nth_element(detours.begin(), detours.begin() + topM, detours.end(),
                     [](const auto &x, const auto &y) { return x.first > y.first; });
    detours.resize(topM);

    const SegmentSummary baseSum = twIndex_.fullSummary();
    const double baseObj = static_cast<double>(baseSum.cost)
                         + alpha_ * static_cast<double>(baseSum.timeWarp);

    std::vector<int> bestChainTour;
    int64_t bestChainCost = kInf64;
    int64_t bestChainTW   = kInf64;
    double bestChainObj   = baseObj;
    bool improved         = false;

    RouteTimeWarpIndex tmpIndex;
    std::vector<int> tmpTour;

    for (const auto &[det, fromPos] : detours) {
        if (timer.isTimeUp(cfg_.timeLimitSec)) break;
        const int u = tour_[fromPos];

        // Step 1: find best travel-cost relocate destination for u (even if it creates some Time-Warp)
        int bestAfter = -1;
        int64_t bestStep1Cost = kInf64;
        const auto &bwd = prep_.bwdCandidates[u];
        const int lim = std::min<int>(15, static_cast<int>(bwd.size()));
        for (int idx = 0; idx < lim; ++idx) {
            int j = pos_[bwd[idx]];
            if (j == fromPos || j == fromPos - 1) continue;
            SegmentSummary s1 = twIndex_.evalRelocate(fromPos, j, prob_);
            if (s1.cost < bestStep1Cost && s1.timeWarp > 0) {
                bestStep1Cost = s1.cost;
                bestAfter = j;
            }
        }
        if (bestAfter < 0) continue;

        tmpTour = tour_;
        TabuMove m1;
        m1.type = TabuMoveType::Relocate;
        m1.i = fromPos;
        m1.j = bestAfter;
        applyMoveToTour(tmpTour, m1);

        // Identify the node v incurring the largest local lateness after Step 1
        int worstPos = -1;
        int64_t worstLate = 0;
        int64_t curFin = 0;
        for (int k = 1; k <= n; ++k) {
            int node = tmpTour[k];
            const auto &c = prob_.customers[node];
            int64_t arr = curFin + prob_.getTravel(tmpTour[k - 1], node);
            int64_t fin = std::max<int64_t>(arr, c.e) + c.s;
            int64_t late = fin - c.l;
            if (late > worstLate && node != u) {
                worstLate = late;
                worstPos = k;
            }
            curFin = std::min<int64_t>(fin, c.l);
        }
        if (worstPos < 1) continue;

        // Step 2: relocate ejected node v = tmpTour[worstPos] to its best slot
        tmpIndex.build(tmpTour, prob_);
        std::vector<int> tmpPos(n + 1, 0);
        for (int k = 0; k <= n; ++k) tmpPos[tmpTour[k]] = k;

        const int v = tmpTour[worstPos];
        const auto &bwdV = prep_.bwdCandidates[v];
        const int limV = std::min<int>(25, static_cast<int>(bwdV.size()));

        for (int idx = 0; idx < limV; ++idx) {
            int j2 = tmpPos[bwdV[idx]];
            if (j2 == worstPos || j2 == worstPos - 1) continue;
            SegmentSummary s2 = tmpIndex.evalRelocate(worstPos, j2, prob_);
            double obj2 = static_cast<double>(s2.cost) + alpha_ * static_cast<double>(s2.timeWarp);

            bool beatsBestFeas = (s2.timeWarp == 0) && (!hasFeasible_ || s2.cost < bestFeasCost_);
            bool beatsCurr = (obj2 < bestChainObj - 1e-6);
            if (beatsBestFeas || beatsCurr) {
                bestChainObj  = obj2;
                bestChainCost = s2.cost;
                bestChainTW   = s2.timeWarp;
                bestChainTour = tmpTour;
                TabuMove m2;
                m2.type = TabuMoveType::Relocate;
                m2.i = worstPos;
                m2.j = j2;
                applyMoveToTour(bestChainTour, m2);
                improved = true;
            }
        }
    }

    if (improved) {
        tour_ = std::move(bestChainTour);
        syncPositions();
        twIndex_.build(tour_, prob_);
        mem_.currentHash = mem_.computeTourHash(tour_);
        if (bestChainTW == 0) {
            if (!hasFeasible_ || bestChainCost < bestFeasCost_) {
                hasFeasible_  = true;
                bestFeasCost_ = bestChainCost;
                bestFeasTour_ = tour_;
                bestIter_     = iter;
                bestTimeSec_  = timer.elapsedSeconds();
            }
            elite_.tryInsert(tour_, bestChainCost, mem_.currentHash);
        }
    }
    return improved;
}

bool TabuSolver::repairViolatedNodesExact(int iter, const Timer &timer) {
    // Phase-1 exact fallback: scans ALL N positions (unrestricted by Granular List)
    // for the small set of nodes currently incurring local Time-Warp violations (and
    // their immediate predecessors). Costs only a few milliseconds even at N = 1000
    // and guarantees no feasible slot is permanently pruned by Granular Search.
    const int n = prob_.n;
    const SegmentSummary baseSum = twIndex_.fullSummary();
    if (baseSum.timeWarp == 0 || timer.isTimeUp(cfg_.timeLimitSec)) return false;

    std::vector<int> latePos;
    latePos.reserve(64);
    int64_t curFin = 0;
    for (int k = 1; k <= n; ++k) {
        const int u = tour_[k];
        const auto &c = prob_.customers[u];
        int64_t arr = curFin + prob_.getTravel(tour_[k - 1], u);
        int64_t fin = std::max<int64_t>(arr, c.e) + c.s;
        if (fin > c.l) {
            latePos.push_back(k);
            if (k > 1) latePos.push_back(k - 1);
        }
        curFin = std::min<int64_t>(fin, c.l);
    }
    if (latePos.empty()) return false;
    std::sort(latePos.begin(), latePos.end());
    latePos.erase(std::unique(latePos.begin(), latePos.end()), latePos.end());
    if (latePos.size() > 30) {
        std::shuffle(latePos.begin(), latePos.end(), rng_);
        latePos.resize(30);
    }

    TabuMove bestM;
    int64_t bestTW = baseSum.timeWarp;
    int64_t bestCost = baseSum.cost;

    for (int i : latePos) {
        if (timer.isTimeUp(cfg_.timeLimitSec)) break;
        const int u = tour_[i];
        const auto &cu = prob_.customers[u];
        for (int j = 0; j <= n; ++j) {
            if (j == i || j == i - 1) continue;
            // Quick O(1) compatibility screen on incoming arc (tour[j] -> u)
            const int p = tour_[j];
            const int64_t ep = (p == 0) ? 0 : static_cast<int64_t>(prob_.customers[p].e) + prob_.customers[p].s;
            if (ep + prob_.getTravel(p, u) + cu.s > cu.l) continue;

            SegmentSummary s = twIndex_.evalRelocate(i, j, prob_);
            if (s.timeWarp < bestTW || (s.timeWarp == bestTW && s.cost < bestCost)) {
                // Respect Tabu memory unless triggering Phase-1 Aspiration (new global min TW or feasible!)
                bool asp = (s.timeWarp == 0) || (s.timeWarp < bestMinTW_);
                if (!asp) {
                    TabuMove chk;
                    chk.type = TabuMoveType::Relocate;
                    chk.i = i;
                    chk.j = j;
                    fillMoveArcs(tour_, chk);
                    bool isT = false;
                    for (int k = 0; k < chk.numAdded; ++k) {
                        if (mem_.isArcTabu(chk.added[k].u, chk.added[k].v, iter)) {
                            isT = true;
                            break;
                        }
                    }
                    if (isT) continue;
                }
                bestTW = s.timeWarp;
                bestCost = s.cost;
                bestM.type = TabuMoveType::Relocate;
                bestM.i = i;
                bestM.j = j;
                bestM.newCost = s.cost;
                bestM.newTW = s.timeWarp;
            }
        }
        // Also check nearby Swaps around violated positions (unjams 2-node medium-TW inversions!)
        if (cfg_.useOrOptAndSwap) {
            const int lo = std::max(1, i - 35);
            const int hi = std::min(n, i + 35);
            for (int j = lo; j <= hi; ++j) {
                if (j == i) continue;
                int a = std::min(i, j), b = std::max(i, j);
                SegmentSummary s = twIndex_.evalSwap(a, b, prob_);
                if (s.timeWarp < bestTW || (s.timeWarp == bestTW && s.cost < bestCost)) {
                    bool asp = (s.timeWarp == 0) || (s.timeWarp < bestMinTW_);
                    if (!asp) {
                        TabuMove chk;
                        chk.type = TabuMoveType::Swap;
                        chk.i = a;
                        chk.j = b;
                        fillMoveArcs(tour_, chk);
                        bool isT = false;
                        for (int k = 0; k < chk.numAdded; ++k) {
                            if (mem_.isArcTabu(chk.added[k].u, chk.added[k].v, iter)) {
                                isT = true;
                                break;
                            }
                        }
                        if (isT) continue;
                    }
                    bestTW = s.timeWarp;
                    bestCost = s.cost;
                    bestM.type = TabuMoveType::Swap;
                    bestM.i = a;
                    bestM.j = b;
                    bestM.newCost = s.cost;
                    bestM.newTW = s.timeWarp;
                }
            }
        }
    }

    if (bestM.type == TabuMoveType::None) return false;

    fillMoveArcs(tour_, bestM);
    applyMoveToTour(tour_, bestM);
    syncPositions();
    twIndex_.build(tour_, prob_);
    const SegmentSummary &curSum = twIndex_.fullSummary();
    const uint64_t newHash = mem_.computeTourHash(tour_);
    mem_.recordMoveAndReact(bestM, iter, newHash, cfg_);

    if (curSum.timeWarp == 0) {
        hasFeasible_  = true;
        bestFeasCost_ = curSum.cost;
        bestFeasTour_ = tour_;
        bestIter_     = iter;
        bestTimeSec_  = timer.elapsedSeconds();
        elite_.tryInsert(tour_, curSum.cost, newHash);
    } else if (curSum.timeWarp < bestMinTW_ ||
               (curSum.timeWarp == bestMinTW_ && curSum.cost < bestInfeasCost_)) {
        bestMinTW_      = curSum.timeWarp;
        bestInfeasCost_ = curSum.cost;
        bestInfeasTour_ = tour_;
    }
    return true;
}

void TabuSolver::runEscapePerturbation(int iter) {
    const int n = prob_.n;
    if (n < 5) return;

    // Low-Warp Local Double-Bridge (4-opt non-reversing perturbation) when already feasible:
    // Cuts a local time-window span into S1 | S2 | S3 | S4 and reconnects as S1 | S4 | S3 | S2,
    // jumping to a genuinely new geometric basin without blowing Time-Warp to 20,000+ on wide!
    if (cfg_.useDoubleBridgeEsc && cfg_.useTimeWarpO1 && hasFeasible_ && n >= 12) {
        int bestA = -1, bestB = -1, bestC = -1, bestD = -1, bestEnd = -1;
        int64_t bestDBTW   = kInf64;
        int64_t bestDBCost = kInf64;

        const double wideFactor = cfg_.useAdaptiveWindowK
            ? std::clamp((prep_.widthRatio - 3.5) / 10.0, 0.0, 1.0)
            : 0.0;
        const int maxSpan = std::min(n, 44 + static_cast<int>(std::round(wideFactor * 100.0)));
        const int minSpan = std::min(n, 10);
        const int numTrials = (wideFactor > 0.2) ? 80 : 45;

        for (int trial = 0; trial < numTrials; ++trial) {
            int span = minSpan + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, maxSpan - minSpan + 1)));
            int start = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, n - span + 1)));
            int end = start + span - 1;
            if (end - start + 1 < 8) continue;

            // Choose 3 interior cut points c1 < c2 < c3 inside [start, end-1]
            int len = end - start + 1;
            int step1 = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, len / 3)));
            int step2 = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, len / 3)));
            int step3 = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, len / 3)));
            int c1 = start + step1 - 1;
            int c2 = c1 + step2;
            int c3 = c2 + step3;
            if (c3 >= end) continue;

            // Evaluate: pref[start-1] (+) S1[start..c1] (+) S4[c3+1..end] (+) S3[c2+1..c3] (+) S2[c1+1..c2] (+) suff[end+1]
            SegmentSummary s = concatSegments(twIndex_.prefix(c1),
                                              twIndex_.queryFwd(c3 + 1, end, prob_), prob_);
            s = concatSegments(s, twIndex_.queryFwd(c2 + 1, c3, prob_), prob_);
            s = concatSegments(s, twIndex_.queryFwd(c1 + 1, c2, prob_), prob_);
            if (end < n) {
                s = concatSegments(s, twIndex_.suffix(end + 1), prob_);
            }

            if (s.timeWarp < bestDBTW || (s.timeWarp == bestDBTW && s.cost < bestDBCost)) {
                bestDBTW   = s.timeWarp;
                bestDBCost = s.cost;
                bestA = start;
                bestB = c1;
                bestC = c2;
                bestD = c3;
                bestEnd = end;
                if (bestDBTW == 0 && trial >= 12) break;
            }
        }

        const double twAllowance = (wideFactor > 0.2) ? (4.0 * prep_.avgEdgeCost) : (2.0 * prep_.avgEdgeCost);
        if (bestA > 0 && bestDBTW <= static_cast<int64_t>(twAllowance)) {
            std::vector<int> nextTour;
            nextTour.reserve(n + 1);
            nextTour.insert(nextTour.end(), tour_.begin(), tour_.begin() + bestB + 1);
            nextTour.insert(nextTour.end(), tour_.begin() + bestD + 1, tour_.begin() + bestEnd + 1);
            nextTour.insert(nextTour.end(), tour_.begin() + bestC + 1, tour_.begin() + bestD + 1);
            nextTour.insert(nextTour.end(), tour_.begin() + bestB + 1, tour_.begin() + bestC + 1);
            if (bestEnd < n) {
                nextTour.insert(nextTour.end(), tour_.begin() + bestEnd + 1, tour_.end());
            }

            // Mark the 4 broken boundary arcs tabu so search explores the new basin
            auto banArc = [&](int idx) {
                if (idx >= 0 && idx < n) {
                    mem_.tabuUntil[static_cast<size_t>(tour_[idx]) * (n + 1) + tour_[idx + 1]] =
                        iter + mem_.currentTenure;
                }
            };
            banArc(bestB);
            banArc(bestC);
            banArc(bestD);
            banArc(bestEnd);

            tour_ = std::move(nextTour);
            syncPositions();
            twIndex_.build(tour_, prob_);
            mem_.currentHash = mem_.computeTourHash(tour_);
            return;
        }
    }

    // Fallback: frequency-guided 1-shift escape
    const int kMoves = std::clamp(n / 25, 3, 12);
    for (int step = 0; step < kMoves; ++step) {
        // Sample 6 random positions, pick the one with highest incident edge frequency
        int bestIdx = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(n));
        int bestScore = -1;
        for (int sample = 0; sample < 6; ++sample) {
            int idx = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(n));
            int f = mem_.arcFreq(tour_[idx - 1], tour_[idx]);
            if (idx < n) f += mem_.arcFreq(tour_[idx], tour_[idx + 1]);
            if (f > bestScore) {
                bestScore = f;
                bestIdx = idx;
            }
        }

        int u = tour_[bestIdx];
        const auto &bwd = prep_.bwdCandidates[u];
        int targetAfter = -1;
        if (!bwd.empty()) {
            int pick = bwd[rng_() % static_cast<uint32_t>(bwd.size())];
            int j = pos_[pick];
            if (j != bestIdx && j != bestIdx - 1) {
                targetAfter = j;
            }
        }
        if (targetAfter < 0) {
            int j = static_cast<int>(rng_() % static_cast<uint32_t>(n + 1));
            if (j == bestIdx || j == bestIdx - 1) continue;
            targetAfter = j;
        }

        TabuMove m;
        m.type = TabuMoveType::Relocate;
        m.i = bestIdx;
        m.j = targetAfter;
        fillMoveArcs(tour_, m);
        applyMoveToTour(tour_, m);
        syncPositions();

        // Mark escaped edges tabu so search does not immediately snap back
        for (int k = 0; k < m.numRemoved; ++k) {
            const auto &e = m.removed[k];
            mem_.tabuUntil[static_cast<size_t>(e.u) * (n + 1) + e.v] = iter + mem_.currentTenure;
        }
    }

    twIndex_.build(tour_, prob_);
    mem_.currentHash = mem_.computeTourHash(tour_);
}

bool TabuSolver::runDestroyRepairKick(int iter, const Timer &timer) {
    const int n = prob_.n;
    if (!hasFeasible_ || n < 12 || timer.isTimeUp(cfg_.timeLimitSec)) return false;

    // Pick base feasible tour: 70% bestFeasTour_, 30% random elite tour for basin diversity
    std::vector<int> partial;
    if (!elite_.empty() && (rng_() % 10 < 3)) {
        const auto &entries = elite_.entries();
        partial = entries[rng_() % static_cast<uint32_t>(entries.size())].tour;
    } else {
        partial = bestFeasTour_;
    }
    if (static_cast<int>(partial.size()) != n + 1) return false;

    // Scale destruction size q with n and time-window width ratio
    const double wideFactor = std::clamp((prep_.widthRatio - 3.5) / 10.0, 0.0, 1.0);
    const int qMin = std::max(6, std::min(12, n / 10));
    const int qMax = std::clamp(static_cast<int>(std::round(n * (0.06 + 0.08 * wideFactor))), qMin, 40);
    const int q = qMin + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, qMax - qMin + 1)));

    std::vector<uint8_t> removedFlag(n + 1, 0);
    std::vector<int> removed;
    removed.reserve(q);

    // 50% Segment Removal (strong geometric restructuring), 50% Related (Shaw) Removal
    if ((rng_() & 1u) == 0u) {
        int startPos = 1 + static_cast<int>(rng_() % static_cast<uint32_t>(std::max(1, n - q + 1)));
        for (int k = 0; k < q && startPos + k <= n; ++k) {
            int u = partial[startPos + k];
            removedFlag[u] = 1;
            removed.push_back(u);
        }
    } else {
        int seedNode = partial[1 + static_cast<int>(rng_() % static_cast<uint32_t>(n))];
        std::vector<std::pair<double, int>> rel;
        rel.reserve(n);
        const auto &sc = prob_.customers[seedNode];
        const double invEdge = 1.0 / std::max(1.0, prep_.avgEdgeCost);
        const double wTime = 0.25 / (1.0 + 1.5 * std::max(0.0, prep_.widthRatio));
        for (int k = 1; k <= n; ++k) {
            int u = partial[k];
            const auto &uc = prob_.customers[u];
            double d = static_cast<double>(prob_.getTravel(seedNode, u) + prob_.getTravel(u, seedNode)) * 0.5 * invEdge;
            double dt = static_cast<double>(std::abs(uc.e - sc.e) + std::abs(uc.l - sc.l)) * invEdge;
            rel.push_back({d + wTime * dt, u});
        }
        std::sort(rel.begin(), rel.end());
        int poolLim = std::min(n, std::max(q * 2, q + 8));
        // Randomized Shaw selection biased toward closest related nodes
        while (static_cast<int>(removed.size()) < q) {
            double u01 = static_cast<double>(rng_() % 10000u) / 10000.0;
            int pickIdx = static_cast<int>(std::floor(std::pow(u01, 2.5) * poolLim));
            if (pickIdx >= poolLim) pickIdx = poolLim - 1;
            int u = rel[pickIdx].second;
            if (!removedFlag[u]) {
                removedFlag[u] = 1;
                removed.push_back(u);
            } else {
                // Linear probe fallback
                for (int j = 0; j < n; ++j) {
                    int cand = rel[j].second;
                    if (!removedFlag[cand]) {
                        removedFlag[cand] = 1;
                        removed.push_back(cand);
                        break;
                    }
                }
            }
        }
    }

    // Compact partial tour preserving depot 0 at index 0
    std::vector<int> curTour;
    curTour.reserve(n + 1);
    curTour.push_back(0);
    for (int k = 1; k <= n; ++k) {
        if (!removedFlag[partial[k]]) {
            curTour.push_back(partial[k]);
        }
    }

    // Repair using O(1) Savelsbergh maxLatestStart feasibility check + 2-Regret / Noisy Greedy
    const bool useRegret2 = (rng_() % 100u) < 60u;
    const int64_t noiseMax = std::clamp<int64_t>(
        static_cast<int64_t>(std::round(0.03 * prep_.avgEdgeCost)), 1, 1000000);
    std::vector<int64_t> finTime;
    std::vector<int64_t> maxLatestStart;
    finTime.reserve(n + 1);
    maxLatestStart.reserve(n + 1);

    auto recomputeSchedule = [&]() {
        const int m = static_cast<int>(curTour.size()) - 1;
        finTime.resize(m + 1);
        maxLatestStart.resize(m + 2);
        finTime[0] = 0;
        for (int k = 1; k <= m; ++k) {
            int u = curTour[k];
            const auto &c = prob_.customers[u];
            int64_t arr = finTime[k - 1] + prob_.getTravel(curTour[k - 1], u);
            finTime[k] = std::max<int64_t>(arr, c.e) + c.s;
        }
        maxLatestStart[m + 1] = kInf64;
        if (m >= 1) {
            int lastU = curTour[m];
            maxLatestStart[m] = static_cast<int64_t>(prob_.customers[lastU].l) - prob_.customers[lastU].s;
            for (int k = m - 1; k >= 1; --k) {
                int u = curTour[k];
                int nxt = curTour[k + 1];
                int64_t ls = static_cast<int64_t>(prob_.customers[u].l) - prob_.customers[u].s;
                int64_t back = maxLatestStart[k + 1] - prob_.getTravel(u, nxt) - prob_.customers[u].s;
                maxLatestStart[k] = std::min(ls, back);
            }
        }
    };

    if (!useRegret2) {
        std::shuffle(removed.begin(), removed.end(), rng_);
    }

    while (!removed.empty()) {
        if (timer.isTimeUp(cfg_.timeLimitSec)) return false;
        recomputeSchedule();
        const int m = static_cast<int>(curTour.size()) - 1;

        int chosenIdx = -1;
        int chosenPos = -1;
        int64_t bestMetric = useRegret2 ? -kInf64 : kInf64;
        int64_t bestTieCost = kInf64;

        const int evalCount = useRegret2 ? static_cast<int>(removed.size()) : 1;
        for (int rIdx = 0; rIdx < evalCount; ++rIdx) {
            int u = removed[rIdx];
            const auto &cu = prob_.customers[u];
            int64_t best1 = kInf64;
            int64_t best2 = kInf64;
            int bestPosU = -1;

            for (int p = 1; p <= m + 1; ++p) {
                int prevNode = curTour[p - 1];
                int64_t arrU = finTime[p - 1] + prob_.getTravel(prevNode, u);
                int64_t finU = std::max<int64_t>(arrU, cu.e) + cu.s;
                if (finU > cu.l) continue;

                int64_t deltaCost = prob_.getTravel(prevNode, u);
                if (p <= m) {
                    int nextNode = curTour[p];
                    if (finU + prob_.getTravel(u, nextNode) > maxLatestStart[p]) continue;
                    deltaCost += prob_.getTravel(u, nextNode) - prob_.getTravel(prevNode, nextNode);
                }

                // Small controlled noise for diversification
                int64_t noise = static_cast<int64_t>(rng_() % static_cast<uint32_t>(2 * noiseMax + 1)) - noiseMax;
                int64_t score = deltaCost + noise;

                if (score < best1) {
                    best2 = best1;
                    best1 = score;
                    bestPosU = p;
                } else if (score < best2) {
                    best2 = score;
                }
            }

            if (bestPosU < 0) return false; // Infeasible partial repair -> fallback safely

            if (useRegret2) {
                int64_t regret = (best2 >= kInf64 / 2) ? (kInf64 / 4) : (best2 - best1);
                if (regret > bestMetric || (regret == bestMetric && best1 < bestTieCost)) {
                    bestMetric = regret;
                    bestTieCost = best1;
                    chosenIdx = rIdx;
                    chosenPos = bestPosU;
                }
            } else {
                chosenIdx = rIdx;
                chosenPos = bestPosU;
            }
        }

        if (chosenIdx < 0 || chosenPos < 1) return false;
        int u = removed[chosenIdx];
        curTour.insert(curTour.begin() + chosenPos, u);
        removed.erase(removed.begin() + chosenIdx);
    }

    // Verify exact feasibility & cost via Time-Warp Monoid BEFORE mutating tour_
    const SegmentSummary checkSum = evaluateTourTimeWarpLinear(curTour, prob_);
    if (checkSum.timeWarp != 0) return false;

    tour_ = std::move(curTour);
    syncPositions();
    twIndex_.build(tour_, prob_);
    const SegmentSummary &ns = twIndex_.fullSummary();

    mem_.currentHash = mem_.computeTourHash(tour_);
    if (ns.cost < bestFeasCost_) {
        bestFeasCost_ = ns.cost;
        bestFeasTour_ = tour_;
        bestIter_     = iter;
        bestTimeSec_  = timer.elapsedSeconds();
    }
    elite_.tryInsert(tour_, ns.cost, mem_.currentHash);
    // Lightly refresh tabu tenures so search immediately descends in the new basin
    std::fill(mem_.tabuUntil.begin(), mem_.tabuUntil.end(), 0);
    return true;
}

void TabuSolver::polishTourShortTabu(std::vector<int> &candidateTour,
                                     int maxSteps,
                                     const Timer &timer) {
    const int n = prob_.n;
    RouteTimeWarpIndex idx;
    idx.build(candidateTour, prob_);
    std::vector<int> localPos(n + 1, 0);
    for (int k = 0; k <= n; ++k) localPos[candidateTour[k]] = k;

    double localAlpha = std::max(alpha_, 4.0 * prep_.avgEdgeCost);

    for (int step = 0; step < maxSteps; ++step) {
        if (timer.isTimeUp(cfg_.timeLimitSec)) break;

        const SegmentSummary cur = idx.fullSummary();
        double bestObj = static_cast<double>(cur.cost) + localAlpha * static_cast<double>(cur.timeWarp);
        TabuMove bestM;

        const int limK = std::min(cfg_.candidateK, 25);
        for (int i = 1; i <= n; ++i) {
            const int u = candidateTour[i];
            const auto &bwd = prep_.bwdCandidates[u];
            const int limB = std::min<int>(limK, static_cast<int>(bwd.size()));
            for (int c = 0; c < limB; ++c) {
                int j = localPos[bwd[c]];
                if (j == i || j == i - 1) continue;
                SegmentSummary s = idx.evalRelocate(i, j, prob_);
                double obj = static_cast<double>(s.cost) + localAlpha * static_cast<double>(s.timeWarp);
                if (obj < bestObj - 1e-6) {
                    bestObj = obj;
                    bestM.type = TabuMoveType::Relocate;
                    bestM.i = i;
                    bestM.j = j;
                    bestM.newCost = s.cost;
                    bestM.newTW = s.timeWarp;
                }
            }
        }

        // Also check 2-opt on granular forward list
        for (int l = 1; l < n; ++l) {
            const auto &fwd = prep_.fwdCandidates[candidateTour[l - 1]];
            const int limF = std::min<int>(limK, static_cast<int>(fwd.size()));
            for (int c = 0; c < limF; ++c) {
                int r = localPos[fwd[c]];
                if (r <= l || r > n) continue;
                SegmentSummary s = idx.evalTwoOpt(l, r, prob_);
                double obj = static_cast<double>(s.cost) + localAlpha * static_cast<double>(s.timeWarp);
                if (obj < bestObj - 1e-6) {
                    bestObj = obj;
                    bestM.type = TabuMoveType::TwoOpt;
                    bestM.i = l;
                    bestM.j = r;
                    bestM.newCost = s.cost;
                    bestM.newTW = s.timeWarp;
                }
            }
        }

        if (bestM.type == TabuMoveType::None) break;

        applyMoveToTour(candidateTour, bestM);
        for (int k = 0; k <= n; ++k) localPos[candidateTour[k]] = k;
        idx.build(candidateTour, prob_);

        localAlpha = (bestM.newTW == 0)
                   ? std::max(cfg_.minAlpha * prep_.avgEdgeCost, localAlpha / (1.0 + cfg_.oscDelta))
                   : std::min(cfg_.maxAlpha * prep_.avgEdgeCost, localAlpha * (1.0 + cfg_.oscDelta));
    }
}

void TabuSolver::runPathRelinking(int iter, const Timer &timer) {
    if (elite_.size() < 2 || timer.isTimeUp(cfg_.timeLimitSec)) return;

    const auto &entries = elite_.entries();
    const int m = static_cast<int>(entries.size());

    // Pick two distinct elite solutions (one top-tier, one diverse partner)
    int idxA = static_cast<int>(rng_() % static_cast<uint32_t>(std::min(m, 4)));
    int idxB = static_cast<int>(rng_() % static_cast<uint32_t>(m));
    if (idxA == idxB) idxB = (idxA + 1) % m;

    std::vector<int> curTour   = entries[idxA].tour;
    const std::vector<int> &guide = entries[idxB].tour;
    const int n = prob_.n;

    // Predecessor of each node in `guide`
    std::vector<int> guidePred(n + 1, -1);
    for (int k = 1; k <= n; ++k) {
        guidePred[guide[k]] = guide[k - 1];
    }

    std::vector<int> curPos(n + 1, 0);
    for (int k = 0; k <= n; ++k) curPos[curTour[k]] = k;

    RouteTimeWarpIndex prIndex;
    prIndex.build(curTour, prob_);

    std::vector<int> bestInterTour;
    int64_t bestInterCost = kInf64;
    int64_t bestInterTW   = kInf64;
    double bestInterObj   = kInfD;

    const int maxSteps = std::min(n, 80);
    const uint64_t hashA = entries[idxA].hash;
    const uint64_t hashB = entries[idxB].hash;

    for (int step = 0; step < maxSteps; ++step) {
        if (timer.isTimeUp(cfg_.timeLimitSec)) break;

        // Collect all nodes whose predecessor in curTour differs from guidePred
        TabuMove bestStep;
        double bestStepObj = kInfD;

        for (int k = 1; k <= n; ++k) {
            int u = curTour[k];
            int desiredPred = guidePred[u];
            if (curTour[k - 1] == desiredPred) continue; // Already matched!

            int targetAfter = curPos[desiredPred];
            if (targetAfter == k || targetAfter == k - 1) continue;

            SegmentSummary s = prIndex.evalRelocate(k, targetAfter, prob_);
            double obj = static_cast<double>(s.cost) + alpha_ * static_cast<double>(s.timeWarp);
            if (obj < bestStepObj) {
                bestStepObj = obj;
                bestStep.type = TabuMoveType::Relocate;
                bestStep.i = k;
                bestStep.j = targetAfter;
                bestStep.newCost = s.cost;
                bestStep.newTW = s.timeWarp;
            }
        }

        if (bestStep.type == TabuMoveType::None) break;

        applyMoveToTour(curTour, bestStep);
        for (int k = 0; k <= n; ++k) curPos[curTour[k]] = k;
        prIndex.build(curTour, prob_);

        // Skip endpoints; record the best intermediate point on the trajectory
        if (step >= 1 && step + 1 < maxSteps) {
            uint64_t h = mem_.computeTourHash(curTour);
            if (h != hashA && h != hashB) {
                bool preferFeas = (bestStep.newTW == 0 && bestInterTW > 0);
                bool betterSame = (bestStep.newTW == 0 && bestInterTW == 0 && bestStep.newCost < bestInterCost);
                bool betterGen  = (bestInterTW > 0 && bestStepObj < bestInterObj);
                if (preferFeas || betterSame || betterGen) {
                    bestInterTour = curTour;
                    bestInterCost = bestStep.newCost;
                    bestInterTW   = bestStep.newTW;
                    bestInterObj  = bestStepObj;
                }
            }
        }
    }

    if (!bestInterTour.empty() && !timer.isTimeUp(cfg_.timeLimitSec)) {
        polishTourShortTabu(bestInterTour, 40, timer);
        SegmentSummary polished = evaluateTourTimeWarpLinear(bestInterTour, prob_);
        uint64_t h = mem_.computeTourHash(bestInterTour);
        if (polished.timeWarp == 0) {
            if (!hasFeasible_ || polished.cost < bestFeasCost_) {
                hasFeasible_  = true;
                bestFeasCost_ = polished.cost;
                bestFeasTour_ = bestInterTour;
                bestIter_     = iter;
                bestTimeSec_  = timer.elapsedSeconds();
            }
            elite_.tryInsert(bestInterTour, polished.cost, h);
        }

        // Adopt the relinked trajectory as new search basin
        tour_ = std::move(bestInterTour);
        syncPositions();
        twIndex_.build(tour_, prob_);
        mem_.currentHash = h;
    }
}

Solution TabuSolver::solve() {
    Timer timer;
    const int n = prob_.n;
    Solution sol;

    // Corner cases N <= 2
    if (n <= 0) {
        sol.feasible = true;
        return sol;
    }
    if (n == 1) {
        sol.route = {1};
        evaluateSolution(prob_, sol, true);
        return sol;
    }
    if (n == 2) {
        Solution s1, s2;
        s1.route = {1, 2};
        s2.route = {2, 1};
        evaluateSolution(prob_, s1, true);
        evaluateSolution(prob_, s2, true);
        if (s1.feasible && (!s2.feasible || s1.travelCost <= s2.travelCost)) return s1;
        if (s2.feasible) return s2;
        return s1;
    }

    // 1. Preprocessing (Open-TSPTW TW Tightening + Granular Candidate Lists)
    const int buildMaxK = cfg_.useAdaptiveWindowK
        ? std::max(cfg_.maxCandidateK, (n <= 450) ? 140 : 112)
        : cfg_.maxCandidateK;
    prep_.build(prob_, buildMaxK);

    // Adaptive window-aware K for Phase 2 (leaves Phase 1 feasibility completely untouched!)
    int effBaseK = cfg_.candidateK;
    int effMaxK  = cfg_.maxCandidateK;
    if (cfg_.useGranularSearch && cfg_.useAdaptiveWindowK && prep_.widthRatio > 3.5) {
        const double wideFactor = std::clamp((prep_.widthRatio - 3.5) / 10.0, 0.0, 1.0);
        const int targetBaseK = (n <= 450)
            ? static_cast<int>(std::round(cfg_.candidateK + wideFactor * 52.0))
            : static_cast<int>(std::round(cfg_.candidateK + wideFactor * 24.0));
        const int targetMaxK  = (n <= 450)
            ? static_cast<int>(std::round(cfg_.maxCandidateK + wideFactor * 76.0))
            : static_cast<int>(std::round(cfg_.maxCandidateK + wideFactor * 48.0));
        effBaseK = std::min(n, std::max(cfg_.candidateK, targetBaseK));
        effMaxK  = std::min(n, std::max(effBaseK, targetMaxK));
    }

    // 2. Initial Tour Construction
    buildInitialTour(timer);

    // 3. Initialize Index, Memory, Penalty & Best Records
    stamp_.assign(n + 2, 0);
    stampVal_ = 0;

    twIndex_.build(tour_, prob_);
    const int scaledMaxT = std::max(cfg_.maxTenure,
                                    static_cast<int>(std::round(3.5 * std::sqrt(static_cast<double>(n)))));
    mem_.init(n, cfg_.seed, cfg_.minTenure, scaledMaxT);
    mem_.currentHash = mem_.computeTourHash(tour_);
    mem_.visitedHashLastIter[mem_.currentHash] = 0;

    alpha_ = cfg_.initAlpha * prep_.avgEdgeCost;
    const double minAlphaScaled = cfg_.minAlpha * prep_.avgEdgeCost;
    const double maxAlphaScaled = cfg_.maxAlpha * prep_.avgEdgeCost;

    const SegmentSummary initSum = twIndex_.fullSummary();
    bestMinTW_      = initSum.timeWarp;
    bestInfeasCost_ = initSum.cost;
    bestInfeasTour_ = tour_;
    if (initSum.timeWarp == 0) {
        hasFeasible_  = true;
        bestFeasCost_ = initSum.cost;
        bestFeasTour_ = tour_;
        bestIter_     = 0;
        bestTimeSec_  = timer.elapsedSeconds();
        elite_.tryInsert(tour_, bestFeasCost_, mem_.currentHash);
    }

    std::ofstream logOut;
    if (!logFilePath_.empty()) {
        logOut.open(logFilePath_);
        if (logOut.is_open()) {
            logOut << "iter,feasible,best_cost,curr_cost,curr_tw,alpha,tenure,time_sec,event\n";
            logOut << "0," << (hasFeasible_ ? 1 : 0) << ","
                   << (hasFeasible_ ? bestFeasCost_ : -1) << ","
                   << initSum.cost << "," << initSum.timeWarp << ","
                   << std::fixed << std::setprecision(4) << alpha_ << ","
                   << mem_.currentTenure << "," << timer.elapsedSeconds() << ",init\n";
        }
    }

    // 4. Main GRTS-PR Loop
    const int ejectPeriod = (n <= 100) ? 140 : ((n <= 300) ? 70 : 45);
    int prThreshold = (n <= 100) ? cfg_.prStagnationIters
                    : ((n <= 300) ? std::min(cfg_.prStagnationIters, 150)
                                  : std::min(cfg_.prStagnationIters, 90));
    if (cfg_.useAdaptiveWindowK && prep_.widthRatio > 5.0 && n <= 450) {
        prThreshold = std::min(prThreshold, 100);
    }

    // Build active neighborhood ring for Round-Robin / Token-Ring scheduling
    std::vector<int> activeRing;
    activeRing.push_back(0); // Relocate
    activeRing.push_back(1); // TwoOpt
    if (cfg_.useOrOptAndSwap) activeRing.push_back(2); // OrOpt(2,3)
    if (cfg_.useRevOrOpt)     activeRing.push_back(3); // RevOrOpt(2,3)
    if (cfg_.useOrOptAndSwap) activeRing.push_back(4); // Swap

    // Patience thresholds for Token-Ring (switch when current move stagnates for P iters)
    const int ringPatience[5] = {14, 12, 7, 7, 7};
    int ringIdx = 0;
    int ringStagnant = 0;
    const int rrBlockSize = 3;

    int iter = 0;
    int itersSinceBest = 0;
    int itersSinceBasinTW = 0;
    int64_t basinMinTW = initSum.timeWarp;
    int phase1StallCount = 0;
    int escapeCount = 0;
    int prCount = 0;
    int ejectCount = 0;
    int widenCounter = 0;
    int deepStagCount = 0;

    while (!timer.isTimeUp(cfg_.timeLimitSec)) {
        ++iter;
        ++itersSinceBest;
        ++itersSinceBasinTW;

        // Dynamic Granularity: widen K temporarily when stagnating (window-aware in Phase 2)
        int activeK = hasFeasible_ ? effBaseK : cfg_.candidateK;
        if (widenCounter > 0) {
            activeK = hasFeasible_ ? effMaxK : cfg_.maxCandidateK;
            --widenCounter;
        }

        // Determine neighborhood filter according to MoveStrategy
        int nbFilter = -1; // Union (default)
        if (cfg_.moveStrategy == MoveStrategy::RoundRobin) {
            if (!hasFeasible_) {
                nbFilter = ((iter / rrBlockSize) % 2); // Relocate <-> TwoOpt in Phase 1
            } else {
                nbFilter = activeRing[(iter / rrBlockSize) % activeRing.size()];
            }
        } else if (cfg_.moveStrategy == MoveStrategy::TokenRing) {
            if (!hasFeasible_) {
                nbFilter = activeRing[ringIdx % 2]; // Fast Relocate <-> TwoOpt ring in Phase 1
            } else {
                nbFilter = activeRing[ringIdx % activeRing.size()];
            }
        }

        const SegmentSummary prevSum = twIndex_.fullSummary();
        const double prevPenObj = static_cast<double>(prevSum.cost)
                                + alpha_ * static_cast<double>(prevSum.timeWarp);

        TabuMove move = selectBestMove(iter, activeK, nbFilter, timer);
        if (move.type == TabuMoveType::None) {
            if (cfg_.moveStrategy == MoveStrategy::TokenRing) {
                ringIdx = (ringIdx + 1) % static_cast<int>(activeRing.size());
                ringStagnant = 0;
                continue;
            }
            break;
        }

        // Apply selected move & update index
        applyMoveToTour(tour_, move);
        syncPositions();
        twIndex_.build(tour_, prob_);

        const SegmentSummary &curSum = twIndex_.fullSummary();
        const uint64_t newHash = mem_.computeTourHash(tour_);

        // Token-Ring transition update
        if (cfg_.moveStrategy == MoveStrategy::TokenRing) {
            const double newPenObj = static_cast<double>(curSum.cost)
                                   + alpha_ * static_cast<double>(curSum.timeWarp);
            const bool moveImproved = move.isAspiration || (newPenObj < prevPenObj - 1e-6);
            if (moveImproved) {
                ringStagnant = 0;
            } else {
                ++ringStagnant;
                const int pat = !hasFeasible_ ? 6 : ringPatience[nbFilter];
                if (ringStagnant >= pat) {
                    ringIdx = (ringIdx + 1) % static_cast<int>(activeRing.size());
                    ringStagnant = 0;
                }
            }
        }

        // Update best records
        bool newRecord = false;
        if (curSum.timeWarp == 0) {
            if (!hasFeasible_ || curSum.cost < bestFeasCost_) {
                hasFeasible_  = true;
                bestFeasCost_ = curSum.cost;
                bestFeasTour_ = tour_;
                bestIter_     = iter;
                bestTimeSec_  = timer.elapsedSeconds();
                itersSinceBest = 0;
                newRecord = true;
            }
            elite_.tryInsert(tour_, curSum.cost, newHash);
        } else if (!hasFeasible_) {
            if (curSum.timeWarp < basinMinTW) {
                basinMinTW = curSum.timeWarp;
                itersSinceBasinTW = 0;
            }
            if (curSum.timeWarp < bestMinTW_ ||
                (curSum.timeWarp == bestMinTW_ && curSum.cost < bestInfeasCost_)) {
                bestMinTW_      = curSum.timeWarp;
                bestInfeasCost_ = curSum.cost;
                bestInfeasTour_ = tour_;
                itersSinceBest  = 0;
            }
        }

        // Reactive Tabu Search update
        bool needEscape = mem_.recordMoveAndReact(move, iter, newHash, cfg_);

        // Strategic Oscillation (adjust penalty weight alpha)
        // Note: In Phase 1 when TW is still large (wide-window zigzag), cap alpha to a balanced
        // multiple of avgEdgeCost so search shortens route detours and Time-Warp together
        // instead of adding +1500 distance just to shave -1 unit of Time-Warp!
        if (cfg_.useOscillation) {
            if (curSum.timeWarp == 0) {
                alpha_ = std::max(minAlphaScaled, alpha_ / (1.0 + cfg_.oscDelta));
            } else {
                // Keep alpha balanced while route detours are shrinking; lift cap if TW stalls
                double phase1Cap = (!hasFeasible_ && curSum.timeWarp > 1500 && itersSinceBasinTW < 60)
                                 ? (35.0 * prep_.avgEdgeCost)
                                 : maxAlphaScaled;
                alpha_ = std::min(phase1Cap, alpha_ * (1.0 + cfg_.oscDelta));
            }
        }

        if (newRecord && logOut.is_open()) {
            logOut << iter << ",1," << bestFeasCost_ << ","
                   << curSum.cost << "," << curSum.timeWarp << ","
                   << std::fixed << std::setprecision(4) << alpha_ << ","
                   << mem_.currentTenure << "," << timer.elapsedSeconds() << ",new_best\n";
        }

        // Reactive Escape perturbation
        if (needEscape && !timer.isTimeUp(cfg_.timeLimitSec)) {
            runEscapePerturbation(iter);
            ++escapeCount;
            if (logOut.is_open()) {
                logOut << iter << "," << (hasFeasible_ ? 1 : 0) << ","
                       << (hasFeasible_ ? bestFeasCost_ : -1) << ","
                       << twIndex_.fullSummary().cost << "," << twIndex_.fullSummary().timeWarp << ","
                       << std::fixed << std::setprecision(4) << alpha_ << ","
                       << mem_.currentTenure << "," << timer.elapsedSeconds() << ",escape\n";
            }
        }

        // Phase-1 exact violated-node fallback (immune to Granular pruning, respects Tabu/Aspiration)
        if (!hasFeasible_ && cfg_.useTimeWarpO1 && (iter % 35 == 0) &&
            !timer.isTimeUp(cfg_.timeLimitSec)) {
            if (repairViolatedNodesExact(iter, timer)) {
                if (hasFeasible_) {
                    itersSinceBest = 0;
                    if (logOut.is_open()) {
                        logOut << iter << ",1," << bestFeasCost_ << ","
                               << twIndex_.fullSummary().cost << ",0,"
                               << std::fixed << std::setprecision(4) << alpha_ << ","
                               << mem_.currentTenure << "," << timer.elapsedSeconds() << ",exact_repair_feas\n";
                    }
                }
            }
        }

        // Phase-1 targeted unjam & controlled basin switch (tracked per-basin via itersSinceBasinTW
        // so a restarted tour gets full room to descend from initial TW down to 0!):
        if (!hasFeasible_ && itersSinceBasinTW >= 180 && !timer.isTimeUp(cfg_.timeLimitSec)) {
            ++phase1StallCount;
            if (cfg_.useGranularSearch && (phase1StallCount % 3 == 0)) {
                bool useSoft = ((phase1StallCount / 3) % 2 == 1);
                tour_ = buildWindowedInsertionTour(2 + phase1StallCount, useSoft);
                syncPositions();
                twIndex_.build(tour_, prob_);
                mem_.currentHash = mem_.computeTourHash(tour_);
                std::fill(mem_.tabuUntil.begin(), mem_.tabuUntil.end(), 0);
                alpha_ = cfg_.initAlpha * prep_.avgEdgeCost;

                const SegmentSummary &rs = twIndex_.fullSummary();
                basinMinTW = rs.timeWarp;
                if (rs.timeWarp == 0) {
                    hasFeasible_  = true;
                    bestFeasCost_ = rs.cost;
                    bestFeasTour_ = tour_;
                    bestIter_     = iter;
                    bestTimeSec_  = timer.elapsedSeconds();
                    elite_.tryInsert(tour_, rs.cost, mem_.currentHash);
                } else if (rs.timeWarp < bestMinTW_ ||
                           (rs.timeWarp == bestMinTW_ && rs.cost < bestInfeasCost_)) {
                    bestMinTW_      = rs.timeWarp;
                    bestInfeasCost_ = rs.cost;
                    bestInfeasTour_ = tour_;
                }
            } else {
                std::vector<int> badPos;
                int64_t cFin = 0;
                for (int k = 1; k <= n; ++k) {
                    int u = tour_[k];
                    const auto &c = prob_.customers[u];
                    int64_t arr = cFin + prob_.getTravel(tour_[k - 1], u);
                    int64_t fin = std::max<int64_t>(arr, c.e) + c.s;
                    if (fin > c.l) {
                        badPos.push_back(k);
                        if (k > 1) badPos.push_back(k - 1);
                        if (k > 2) badPos.push_back(k - 2);
                    }
                    cFin = std::min<int64_t>(fin, c.l);
                }
                int shakes = std::min<int>(5, static_cast<int>(badPos.size()));
                for (int s = 0; s < shakes; ++s) {
                    int idx = badPos[rng_() % static_cast<uint32_t>(badPos.size())];
                    int u = tour_[idx];
                    const auto &bwd = prep_.bwdCandidates[u];
                    if (bwd.empty()) continue;
                    int pick = bwd[rng_() % static_cast<uint32_t>(std::min<size_t>(bwd.size(), 30))];
                    int j = pos_[pick];
                    if (j == idx || j == idx - 1) continue;
                    TabuMove m;
                    m.type = TabuMoveType::Relocate;
                    m.i = idx;
                    m.j = j;
                    fillMoveArcs(tour_, m);
                    applyMoveToTour(tour_, m);
                    syncPositions();
                    for (int k = 0; k < m.numRemoved; ++k) {
                        mem_.tabuUntil[static_cast<size_t>(m.removed[k].u) * (n + 1) + m.removed[k].v] =
                            iter + mem_.currentTenure;
                    }
                }
                alpha_ = std::min(alpha_, 25.0 * prep_.avgEdgeCost);
                twIndex_.build(tour_, prob_);
                mem_.currentHash = mem_.computeTourHash(tour_);
                basinMinTW = twIndex_.fullSummary().timeWarp;
            }
            ++escapeCount;
            itersSinceBasinTW = 0;
            itersSinceBest = 0;
        }

        // Mild stagnation -> Dynamic Granularity widening + 2-step Ejection Chain
        if (itersSinceBest > 0 && itersSinceBest % ejectPeriod == 0 && !timer.isTimeUp(cfg_.timeLimitSec)) {
            widenCounter = 12;
            if (cfg_.useEjectionChain) {
                if (tryEjectionChain(iter, timer)) {
                    ++ejectCount;
                    itersSinceBest = 0;
                    if (logOut.is_open()) {
                        logOut << iter << "," << (hasFeasible_ ? 1 : 0) << ","
                               << (hasFeasible_ ? bestFeasCost_ : -1) << ","
                               << twIndex_.fullSummary().cost << "," << twIndex_.fullSummary().timeWarp << ","
                               << std::fixed << std::setprecision(4) << alpha_ << ","
                               << mem_.currentTenure << "," << timer.elapsedSeconds() << ",ejection\n";
                    }
                }
            }
        }

        // Deep stagnation -> Alternate Destroy-Repair Kick, Path Relinking, and Wide Double-Bridge
        if (itersSinceBest >= prThreshold && !timer.isTimeUp(cfg_.timeLimitSec)) {
            ++deepStagCount;
            const int mode = deepStagCount % 3;
            bool didAction = false;

            if (hasFeasible_ && cfg_.useDestroyRepairEsc && mode == 1) {
                didAction = runDestroyRepairKick(iter, timer);
                if (didAction) {
                    ++escapeCount;
                    if (logOut.is_open()) {
                        logOut << iter << ",1," << bestFeasCost_ << ","
                               << twIndex_.fullSummary().cost << ",0,"
                               << std::fixed << std::setprecision(4) << alpha_ << ","
                               << mem_.currentTenure << "," << timer.elapsedSeconds() << ",destroy_repair\n";
                    }
                }
            }

            if (!didAction && cfg_.usePathRelinking && elite_.size() >= 2 && mode != 0) {
                runPathRelinking(iter, timer);
                ++prCount;
                didAction = true;
                if (logOut.is_open()) {
                    logOut << iter << "," << (hasFeasible_ ? 1 : 0) << ","
                           << (hasFeasible_ ? bestFeasCost_ : -1) << ","
                           << twIndex_.fullSummary().cost << "," << twIndex_.fullSummary().timeWarp << ","
                           << std::fixed << std::setprecision(4) << alpha_ << ","
                           << mem_.currentTenure << "," << timer.elapsedSeconds() << ",path_relinking\n";
                }
            }

            if (!didAction) {
                // Diversified escape from best or elite basin using wide Double-Bridge
                if (hasFeasible_) {
                    if (!elite_.empty() && (rng_() % 10u < 3u)) {
                        const auto &entries = elite_.entries();
                        tour_ = entries[rng_() % static_cast<uint32_t>(entries.size())].tour;
                    } else {
                        tour_ = bestFeasTour_;
                    }
                    syncPositions();
                    twIndex_.build(tour_, prob_);
                }
                runEscapePerturbation(iter);
                ++escapeCount;
            }
            itersSinceBest = 0;
        }
    }

    totalIters_ = iter;

    if (logOut.is_open()) {
        logOut << "# summary: total_iters=" << totalIters_
               << " best_iter=" << bestIter_
               << " best_time=" << std::fixed << std::setprecision(4) << bestTimeSec_
               << " escapes=" << escapeCount
               << " ejections=" << ejectCount
               << " path_relinkings=" << prCount
               << " elite_size=" << elite_.size() << "\n";
    }

    // 5. Convert best tour to Solution and verify independently via evaluateSolution()
    const std::vector<int> &finalTour = hasFeasible_ ? bestFeasTour_ : bestInfeasTour_;
    sol.route.assign(finalTour.begin() + 1, finalTour.end());
    evaluateSolution(prob_, sol, true);
    return sol;
}

Solution solveTabu(const Problem &problem,
                   const TabuConfig &cfg,
                   const std::string &logFilePath) {
    TabuSolver solver(problem, cfg, logFilePath);
    return solver.solve();
}
