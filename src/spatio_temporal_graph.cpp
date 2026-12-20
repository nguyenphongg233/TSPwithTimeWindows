#include "spatio_temporal_graph.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

SpatioTemporalGraph::SpatioTemporalGraph(const Problem &prob, int candidateK)
    : prob_(prob),
      candidateK_(std::max(12, candidateK)),
      tightE_(static_cast<size_t>(prob.n + 1), 0),
      tightL_(static_cast<size_t>(prob.n + 1), 0),
      outCandidates_(static_cast<size_t>(prob.n + 1)),
      inCandidates_(static_cast<size_t>(prob.n + 1)),
      urgentOrder_(static_cast<size_t>(prob.n)) {
    for (int u = 1; u <= prob_.n; u++) {
        tightE_[u] = prob_.customers[u].e;
        tightL_[u] = prob_.customers[u].l;
    }

    buildDenseExact();

    std::iota(urgentOrder_.begin(), urgentOrder_.end(), 1);
    std::sort(urgentOrder_.begin(), urgentOrder_.end(), [&](int a, int b) {
        const int64_t capA = tightL_[a] - prob_.customers[a].s;
        const int64_t capB = tightL_[b] - prob_.customers[b].s;
        if (capA != capB) return capA < capB;
        return tightE_[a] < tightE_[b];
    });
}

void SpatioTemporalGraph::buildDenseExact() {
    const int n = prob_.n;
    const int stride = n + 1;
    compatible_.assign(static_cast<size_t>(stride) * stride, 1);

    bool nonNegative = true;
    for (int u = 1; u <= n; u++) {
        if (prob_.customers[u].s < 0) nonNegative = false;
    }

    for (int u = 0; u <= n; u++) {
        compatible_[static_cast<size_t>(u) * stride + u] = 0;
        const int64_t leaveU = (u == 0) ? 0 : (tightE_[u] + prob_.customers[u].s);
        for (int v = 1; v <= n; v++) {
            if (u == v) continue;
            const int d = prob_.getTravel(u, v);
            if (d < 0) nonNegative = false;
            const int64_t finV = std::max<int64_t>(leaveU + d, tightE_[v]) + prob_.customers[v].s;
            if (finV > tightL_[v]) {
                compatible_[static_cast<size_t>(u) * stride + v] = 0;
            }
        }
    }

    if (nonNegative && n > 1) {
        for (int pass = 0; pass < 3; pass++) {
            bool changed = false;

            for (int v = 1; v <= n; v++) {
                int64_t minArr = std::numeric_limits<int64_t>::max();
                for (int u = 0; u <= n; u++) {
                    if (u == v || !isCompatible(u, v)) continue;
                    const int64_t leaveU = (u == 0) ? 0 : (tightE_[u] + prob_.customers[u].s);
                    minArr = std::min(minArr, leaveU + prob_.getTravel(u, v));
                }
                if (minArr < std::numeric_limits<int64_t>::max() &&
                    minArr > tightE_[v] &&
                    minArr + prob_.customers[v].s <= tightL_[v]) {
                    tightE_[v] = minArr;
                    changed = true;
                }
            }

            int64_t max1MinFin = -1;
            int64_t max2MinFin = -1;
            int max1Node = -1;
            for (int w = 1; w <= n; w++) {
                const int64_t minFinW = tightE_[w] + prob_.customers[w].s;
                if (minFinW > max1MinFin) {
                    max2MinFin = max1MinFin;
                    max1MinFin = minFinW;
                    max1Node = w;
                } else if (minFinW > max2MinFin) {
                    max2MinFin = minFinW;
                }
            }

            for (int u = 1; u <= n; u++) {
                const int64_t otherMaxMinFin = (u == max1Node) ? max2MinFin : max1MinFin;
                if (otherMaxMinFin <= tightL_[u] - prob_.customers[u].s) continue;

                int64_t maxAllowedFinishU = -1;
                for (int q = 1; q <= n; q++) {
                    if (q == u || !isCompatible(u, q)) continue;
                    const int64_t latestLeave = tightL_[q] - prob_.customers[q].s - prob_.getTravel(u, q);
                    maxAllowedFinishU = std::max(maxAllowedFinishU, latestLeave);
                }
                if (maxAllowedFinishU >= tightE_[u] + prob_.customers[u].s && maxAllowedFinishU < tightL_[u]) {
                    tightL_[u] = maxAllowedFinishU;
                    changed = true;
                }
            }

            if (!changed) break;

            for (int u = 0; u <= n; u++) {
                const int64_t leaveU = (u == 0) ? 0 : (tightE_[u] + prob_.customers[u].s);
                for (int v = 1; v <= n; v++) {
                    if (u == v || !isCompatible(u, v)) continue;
                    const int64_t finV = std::max<int64_t>(leaveU + prob_.getTravel(u, v), tightE_[v])
                                       + prob_.customers[v].s;
                    if (finV > tightL_[v]) {
                        compatible_[static_cast<size_t>(u) * stride + v] = 0;
                    }
                }
            }
        }
    }

    if (n <= 0) return;

    const int kDist = std::min(n, (candidateK_ * 3) / 4);
    const int kTemp = std::min(n, candidateK_ - kDist + 8);
    std::vector<std::pair<int64_t, int>> byDist;
    std::vector<std::pair<int64_t, int>> byTemp;
    std::vector<int> seenStamp(static_cast<size_t>(n + 1), 0);
    int stamp = 1;

    byDist.reserve(static_cast<size_t>(n + 1));
    byTemp.reserve(static_cast<size_t>(n + 1));

    for (int u = 0; u <= n; u++) {
        byDist.clear();
        byTemp.clear();
        const int64_t leaveU = (u == 0) ? 0 : (tightE_[u] + prob_.customers[u].s);

        for (int v = 1; v <= n; v++) {
            if (u == v || !isCompatible(u, v)) continue;
            const int d = prob_.getTravel(u, v);
            const int64_t minWait = std::max<int64_t>(0, tightE_[v] - (leaveU + d));
            const int64_t slackGap = std::max<int64_t>(0, (tightL_[v] - prob_.customers[v].s) - (leaveU + d));
            byDist.push_back({d, v});
            byTemp.push_back({static_cast<int64_t>(d) * 4 + minWait + slackGap / 8, v});
        }

        const int m1 = std::min(kDist, static_cast<int>(byDist.size()));
        if (m1 < static_cast<int>(byDist.size())) {
            std::partial_sort(byDist.begin(), byDist.begin() + m1, byDist.end());
        } else {
            std::sort(byDist.begin(), byDist.end());
        }

        const int m2 = std::min(kTemp, static_cast<int>(byTemp.size()));
        if (m2 < static_cast<int>(byTemp.size())) {
            std::partial_sort(byTemp.begin(), byTemp.begin() + m2, byTemp.end());
        } else {
            std::sort(byTemp.begin(), byTemp.end());
        }

        stamp++;
        outCandidates_[u].reserve(static_cast<size_t>(std::min(n, candidateK_)));
        for (int i = 0; i < m1 && static_cast<int>(outCandidates_[u].size()) < candidateK_; i++) {
            const int v = byDist[i].second;
            if (seenStamp[v] != stamp) {
                seenStamp[v] = stamp;
                outCandidates_[u].push_back(v);
            }
        }
        for (int i = 0; i < m2 && static_cast<int>(outCandidates_[u].size()) < candidateK_; i++) {
            const int v = byTemp[i].second;
            if (seenStamp[v] != stamp) {
                seenStamp[v] = stamp;
                outCandidates_[u].push_back(v);
            }
        }
    }

    for (int v = 1; v <= n; v++) {
        byDist.clear();
        byTemp.clear();
        const int64_t maxStartV = tightL_[v] - prob_.customers[v].s;

        for (int u = 0; u <= n; u++) {
            if (u == v || !isCompatible(u, v)) continue;
            const int d = prob_.getTravel(u, v);
            const int64_t leaveU = (u == 0) ? 0 : (tightE_[u] + prob_.customers[u].s);
            const int64_t gap = std::max<int64_t>(0, maxStartV - (leaveU + d));
            byDist.push_back({d, u});
            byTemp.push_back({static_cast<int64_t>(d) * 4 + gap / 8, u});
        }

        const int m1 = std::min(kDist, static_cast<int>(byDist.size()));
        if (m1 < static_cast<int>(byDist.size())) {
            std::partial_sort(byDist.begin(), byDist.begin() + m1, byDist.end());
        } else {
            std::sort(byDist.begin(), byDist.end());
        }

        const int m2 = std::min(kTemp, static_cast<int>(byTemp.size()));
        if (m2 < static_cast<int>(byTemp.size())) {
            std::partial_sort(byTemp.begin(), byTemp.begin() + m2, byTemp.end());
        } else {
            std::sort(byTemp.begin(), byTemp.end());
        }

        stamp++;
        inCandidates_[v].reserve(static_cast<size_t>(std::min(n + 1, candidateK_)));
        for (int i = 0; i < m1 && static_cast<int>(inCandidates_[v].size()) < candidateK_; i++) {
            const int u = byDist[i].second;
            if (seenStamp[u] != stamp) {
                seenStamp[u] = stamp;
                inCandidates_[v].push_back(u);
            }
        }
        for (int i = 0; i < m2 && static_cast<int>(inCandidates_[v].size()) < candidateK_; i++) {
            const int u = byTemp[i].second;
            if (seenStamp[u] != stamp) {
                seenStamp[u] = stamp;
                inCandidates_[v].push_back(u);
            }
        }
    }
}

