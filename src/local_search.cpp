#include "local_search.hpp"
#include "evaluator.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace {
constexpr int64_t LS_INFEASIBLE_SLACK = -1000000000000000LL;
}

LocalSearchEngine::LocalSearchEngine(const Problem &prob, int candidateK) : prob_(prob),
      candidateK_(std::max(5, candidateK)),
      tightE_(prob.n + 1, 0),
      tightL_(prob.n + 1, 0),
      compatible_(static_cast<size_t>(prob.n + 1) * (prob.n + 1), 1),
      candidates_(prob.n + 1),
      posOfNode_(prob.n + 1, -1),
      fwdEdgePrefix_(prob.n, 0),
      revEdgePrefix_(prob.n, 0),
      maxLatestStart_(prob.n, 0) {
    tightenTimeWindows();

    const int n = prob_.n;
    if (n > 0) {
        std::vector<std::pair<int, int>> distList;
        distList.reserve(n);
        const int keepK = std::min(n, candidateK_);

        for (int u = 0; u <= n; u++) {
            distList.clear();
            for (int v = 1; v <= n; v++) {
                if (u == v) continue;
                if (!isCompatible(u, v) && (u == 0 || !isCompatible(v, u))) continue;
                int bestDir = prob_.getTravel(u, v);
                if (u > 0) {
                    bestDir = std::min(bestDir, prob_.getTravel(v, u));
                }
                distList.push_back({bestDir, v});
            }
            const int m = std::min(keepK, static_cast<int>(distList.size()));
            if (m < static_cast<int>(distList.size())) {
                std::partial_sort(distList.begin(), distList.begin() + m, distList.end());
            } else {
                std::sort(distList.begin(), distList.end());
            }
            candidates_[u].reserve(m);
            for (int idx = 0; idx < m; idx++) {
                candidates_[u].push_back(distList[idx].second);
            }
        }
    }

    activeIndices_.reserve(n);
}

void LocalSearchEngine::tightenTimeWindows() {
    const int n = prob_.n;
    const int stride = n + 1;
    bool nonNegative = true;

    for (int u = 1; u <= n; u++) {
        tightE_[u] = prob_.customers[u].e;
        tightL_[u] = prob_.customers[u].l;
        if (prob_.customers[u].s < 0) nonNegative = false;
    }

    for (int u = 0; u <= n; u++) {
        compatible_[static_cast<size_t>(u) * stride + u] = 0;
        const int64_t earliestLeaveU = (u == 0) ? 0 : (tightE_[u] + prob_.customers[u].s);
        for (int v = 1; v <= n; v++) {
            if (u == v) continue;
            const int d = prob_.getTravel(u, v);
            if (d < 0) nonNegative = false;
            const int64_t arrV = earliestLeaveU + d;
            const int64_t finV = std::max<int64_t>(arrV, tightE_[v]) + prob_.customers[v].s;
            if (finV > tightL_[v]) {
                compatible_[static_cast<size_t>(u) * stride + v] = 0;
            }
        }
    }

    if (!nonNegative || n <= 1) return;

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

void LocalSearchEngine::rebuildMaxLatestStart(const Solution &sol) noexcept {
    const int n = prob_.n;
    maxLatestStart_.resize(n);
    if (n <= 0) return;

    const int lastNode = sol.route[n - 1];
    const int64_t lastCap = static_cast<int64_t>(prob_.customers[lastNode].l) - prob_.customers[lastNode].s;
    maxLatestStart_[n - 1] = (prob_.customers[lastNode].e <= lastCap) ? lastCap : LS_INFEASIBLE_SLACK;

    for (int k = n - 2; k >= 0; k--) {
        if (maxLatestStart_[k + 1] <= LS_INFEASIBLE_SLACK / 2) {
            maxLatestStart_[k] = LS_INFEASIBLE_SLACK;
            continue;
        }
        const int v = sol.route[k];
        const int w = sol.route[k + 1];
        const int64_t ownCap = static_cast<int64_t>(prob_.customers[v].l) - prob_.customers[v].s;
        const int64_t propCap = maxLatestStart_[k + 1] - prob_.getTravel(v, w) - prob_.customers[v].s;
        const int64_t limitB = std::min(ownCap, propCap);
        maxLatestStart_[k] = (prob_.customers[v].e <= limitB) ? limitB : LS_INFEASIBLE_SLACK;
    }
}

void LocalSearchEngine::updateMaxLatestStart(const Solution &sol, int minPos, int maxPos) noexcept {
    const int n = prob_.n;
    if (n <= 0) return;
    int k = std::min(n - 1, maxPos);

    if (k == n - 1) {
        const int lastNode = sol.route[n - 1];
        const int64_t lastCap = static_cast<int64_t>(prob_.customers[lastNode].l) - prob_.customers[lastNode].s;
        maxLatestStart_[n - 1] = (prob_.customers[lastNode].e <= lastCap) ? lastCap : LS_INFEASIBLE_SLACK;
        k--;
    }

    for (; k >= 0; k--) {
        int64_t newVal = LS_INFEASIBLE_SLACK;
        if (maxLatestStart_[k + 1] > LS_INFEASIBLE_SLACK / 2) {
            const int v = sol.route[k];
            const int w = sol.route[k + 1];
            const int64_t ownCap = static_cast<int64_t>(prob_.customers[v].l) - prob_.customers[v].s;
            const int64_t propCap = maxLatestStart_[k + 1] - prob_.getTravel(v, w) - prob_.customers[v].s;
            const int64_t limitB = std::min(ownCap, propCap);
            if (prob_.customers[v].e <= limitB) {
                newVal = limitB;
            }
        }
        if (k < minPos && newVal == maxLatestStart_[k]) {
            break;
        }
        maxLatestStart_[k] = newVal;
    }
}

bool LocalSearchEngine::isRelocateFeasible(const Solution &sol, int fromPos, int toPos) const noexcept {
    if (fromPos == toPos) return true;
    const int n = prob_.n;

    auto stepTo = [&](int prevNode, int nextNode, int64_t &currFinish) noexcept -> bool {
        const int64_t arr = currFinish + prob_.getTravel(prevNode, nextNode);
        const int64_t st = std::max<int64_t>(arr, prob_.customers[nextNode].e);
        currFinish = st + prob_.customers[nextNode].s;
        return currFinish <= prob_.customers[nextNode].l;
    };

    if (toPos < fromPos) {
        int64_t currFinish = (toPos == 0) ? 0 : sol.finishTime[toPos - 1];
        int prev = (toPos == 0) ? 0 : sol.route[toPos - 1];
        const int moved = sol.route[fromPos];

        if (!stepTo(prev, moved, currFinish)) return false;
        prev = moved;

        for (int k = toPos; k < fromPos; k++) {
            const int v = sol.route[k];
            if (!stepTo(prev, v, currFinish)) return false;
            prev = v;
        }

        if (fromPos + 1 < n) {
            return currFinish + prob_.getTravel(prev, sol.route[fromPos + 1]) <= maxLatestStart_[fromPos + 1];
        }
    } else {
        int64_t currFinish = (fromPos == 0) ? 0 : sol.finishTime[fromPos - 1];
        int prev = (fromPos == 0) ? 0 : sol.route[fromPos - 1];
        const int moved = sol.route[fromPos];

        for (int k = fromPos + 1; k <= toPos; k++) {
            const int v = sol.route[k];
            if (!stepTo(prev, v, currFinish)) return false;
            prev = v;
        }

        if (!stepTo(prev, moved, currFinish)) return false;
        prev = moved;

        if (toPos + 1 < n) {
            return currFinish + prob_.getTravel(prev, sol.route[toPos + 1]) <= maxLatestStart_[toPos + 1];
        }
    }

    return true;
}

void LocalSearchEngine::applyRelocate(Solution &sol, int fromPos, int toPos, int64_t deltaCost) noexcept {
    if (fromPos == toPos) return;
    const int n = prob_.n;
    const int minPos = std::min(fromPos, toPos);
    const int maxPos = std::max(fromPos, toPos);

    const int moved = sol.route[fromPos];
    if (toPos > fromPos) {
        for (int k = fromPos; k < toPos; k++) {
            sol.route[k] = sol.route[k + 1];
        }
    } else {
        for (int k = fromPos; k > toPos; k--) {
            sol.route[k] = sol.route[k - 1];
        }
    }
    sol.route[toPos] = moved;
    sol.travelCost += deltaCost;

    int64_t currFinish = (minPos == 0) ? 0 : sol.finishTime[minPos - 1];
    int prev = (minPos == 0) ? 0 : sol.route[minPos - 1];
    for (int k = minPos; k < n; k++) {
        const int v = sol.route[k];
        const int64_t arr = currFinish + prob_.getTravel(prev, v);
        currFinish = std::max<int64_t>(arr, prob_.customers[v].e) + prob_.customers[v].s;
        if (k > maxPos && currFinish == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currFinish;
        prev = v;
    }
    sol.completionTime = sol.finishTime[n - 1];
    updateMaxLatestStart(sol, minPos, maxPos);
}

bool LocalSearchEngine::relocate(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    const int n = prob_.n;
    if (n <= 1 || static_cast<int>(sol.route.size()) != n) return false;

    rebuildMaxLatestStart(sol);

    activeIndices_.resize(n);
    for (int i = 0; i < n; i++) activeIndices_[i] = i;

    const bool useCandidateFilter = (n > 300);
    if (useCandidateFilter) {
        for (int i = 0; i < n; i++) posOfNode_[sol.route[i]] = i;
    }

    bool anyImproved = false;
    int activeSize = n;
    int stepCount = 0;

    while (activeSize > 0) {
        if ((++stepCount & 31) == 0 && timer.isTimeUp(timeLimitSec)) break;

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int fromPos = activeIndices_[pick];
        const int u = sol.route[fromPos];
        const int uPrev = (fromPos == 0) ? 0 : sol.route[fromPos - 1];

        const int64_t savingRemove = (fromPos == n - 1)
            ? static_cast<int64_t>(prob_.getTravel(uPrev, u))
            : (static_cast<int64_t>(prob_.getTravel(uPrev, u))
               + prob_.getTravel(u, sol.route[fromPos + 1])
               - prob_.getTravel(uPrev, sol.route[fromPos + 1]));

        bool moved = false;

        if (!useCandidateFilter) {
            const int64_t minLeaveU = tightE_[u] + prob_.customers[u].s;
            const int64_t maxStartU = tightL_[u] - prob_.customers[u].s;

            for (int toPos = fromPos - 1; toPos >= 0; toPos--) {
                const int v = sol.route[toPos];
                if (minLeaveU > tightL_[v] - prob_.customers[v].s) break;
                if (!isCompatible(u, v)) continue;
                const int vPrev = (toPos == 0) ? 0 : sol.route[toPos - 1];
                if (!isCompatible(vPrev, u)) continue;

                const int64_t addedInsert = static_cast<int64_t>(prob_.getTravel(vPrev, u))
                                          + prob_.getTravel(u, v)
                                          - prob_.getTravel(vPrev, v);
                const int64_t delta = addedInsert - savingRemove;
                if (delta < 0 && isRelocateFeasible(sol, fromPos, toPos)) {
                    applyRelocate(sol, fromPos, toPos, delta);
                    moved = true;
                    break;
                }
            }

            if (!moved) {
                for (int toPos = fromPos + 1; toPos < n; toPos++) {
                    const int v = sol.route[toPos];
                    if (tightE_[v] + prob_.customers[v].s > maxStartU) break;
                    if (!isCompatible(v, u)) continue;
                    if (toPos + 1 < n && !isCompatible(u, sol.route[toPos + 1])) continue;

                    const int64_t addedInsert = (toPos == n - 1)
                        ? static_cast<int64_t>(prob_.getTravel(v, u))
                        : (static_cast<int64_t>(prob_.getTravel(v, u))
                           + prob_.getTravel(u, sol.route[toPos + 1])
                           - prob_.getTravel(v, sol.route[toPos + 1]));
                    const int64_t delta = addedInsert - savingRemove;
                    if (delta < 0 && isRelocateFeasible(sol, fromPos, toPos)) {
                        applyRelocate(sol, fromPos, toPos, delta);
                        moved = true;
                        break;
                    }
                }
            }
        } else {
            for (int nb : candidates_[u]) {
                const int nbPos = posOfNode_[nb];
                if (nbPos < 0 || nbPos == fromPos) continue;

                const int trialTargets[2] = {
                    (nbPos < fromPos) ? nbPos : std::max(fromPos + 1, nbPos - 1),
                    nbPos
                };
                for (int tIdx = 0; tIdx < 2; tIdx++) {
                    const int toPos = trialTargets[tIdx];
                    if (toPos == fromPos || toPos < 0 || toPos >= n) continue;
                    if (tIdx == 1 && trialTargets[0] == trialTargets[1]) continue;

                    int64_t addedInsert = 0;
                    if (toPos < fromPos) {
                        const int v = sol.route[toPos];
                        const int vPrev = (toPos == 0) ? 0 : sol.route[toPos - 1];
                        if (!isCompatible(vPrev, u) || !isCompatible(u, v)) continue;
                        addedInsert = static_cast<int64_t>(prob_.getTravel(vPrev, u))
                                    + prob_.getTravel(u, v)
                                    - prob_.getTravel(vPrev, v);
                    } else {
                        const int v = sol.route[toPos];
                        if (!isCompatible(v, u)) continue;
                        if (toPos + 1 < n && !isCompatible(u, sol.route[toPos + 1])) continue;
                        addedInsert = (toPos == n - 1)
                            ? static_cast<int64_t>(prob_.getTravel(v, u))
                            : (static_cast<int64_t>(prob_.getTravel(v, u))
                               + prob_.getTravel(u, sol.route[toPos + 1])
                               - prob_.getTravel(v, sol.route[toPos + 1]));
                    }

                    const int64_t delta = addedInsert - savingRemove;
                    if (delta < 0 && isRelocateFeasible(sol, fromPos, toPos)) {
                        const int minP = std::min(fromPos, toPos);
                        const int maxP = std::max(fromPos, toPos);
                        applyRelocate(sol, fromPos, toPos, delta);
                        for (int k = minP; k <= maxP; k++) {
                            posOfNode_[sol.route[k]] = k;
                        }
                        moved = true;
                        break;
                    }
                }
                if (moved) break;
            }
        }

        if (moved) {
            anyImproved = true;
            activeSize = n;
        } else {
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
}

bool LocalSearchEngine::isOrOptFeasible(const Solution &sol, int fromPos, int segLen, int insBefore) const noexcept {
    const int n = prob_.n;
    auto stepTo = [&](int &prevNode, int nextNode, int64_t &currFinish) noexcept -> bool {
        const int64_t arr = currFinish + prob_.getTravel(prevNode, nextNode);
        currFinish = std::max<int64_t>(arr, prob_.customers[nextNode].e) + prob_.customers[nextNode].s;
        prevNode = nextNode;
        return currFinish <= prob_.customers[nextNode].l;
    };

    if (insBefore < fromPos) {
        int64_t currFinish = (insBefore == 0) ? 0 : sol.finishTime[insBefore - 1];
        int prev = (insBefore == 0) ? 0 : sol.route[insBefore - 1];

        for (int k = fromPos; k < fromPos + segLen; k++) {
            if (!stepTo(prev, sol.route[k], currFinish)) return false;
        }
        for (int k = insBefore; k < fromPos; k++) {
            if (!stepTo(prev, sol.route[k], currFinish)) return false;
        }
        if (fromPos + segLen < n) {
            return currFinish + prob_.getTravel(prev, sol.route[fromPos + segLen]) <= maxLatestStart_[fromPos + segLen];
        }
    } else {
        int64_t currFinish = (fromPos == 0) ? 0 : sol.finishTime[fromPos - 1];
        int prev = (fromPos == 0) ? 0 : sol.route[fromPos - 1];

        for (int k = fromPos + segLen; k < insBefore; k++) {
            if (!stepTo(prev, sol.route[k], currFinish)) return false;
        }
        for (int k = fromPos; k < fromPos + segLen; k++) {
            if (!stepTo(prev, sol.route[k], currFinish)) return false;
        }
        if (insBefore < n) {
            return currFinish + prob_.getTravel(prev, sol.route[insBefore]) <= maxLatestStart_[insBefore];
        }
    }
    return true;
}

void LocalSearchEngine::applyOrOpt(Solution &sol, int fromPos, int segLen, int insBefore, int64_t deltaCost) noexcept {
    const int n = prob_.n;
    int minPos = 0;
    int maxPos = 0;

    if (insBefore < fromPos) {
        minPos = insBefore;
        maxPos = fromPos + segLen - 1;
        std::rotate(sol.route.begin() + insBefore,
                    sol.route.begin() + fromPos,
                    sol.route.begin() + fromPos + segLen);
    } else {
        minPos = fromPos;
        maxPos = insBefore - 1;
        std::rotate(sol.route.begin() + fromPos,
                    sol.route.begin() + fromPos + segLen,
                    sol.route.begin() + insBefore);
    }

    sol.travelCost += deltaCost;

    int64_t currFinish = (minPos == 0) ? 0 : sol.finishTime[minPos - 1];
    int prev = (minPos == 0) ? 0 : sol.route[minPos - 1];
    for (int k = minPos; k < n; k++) {
        const int v = sol.route[k];
        const int64_t arr = currFinish + prob_.getTravel(prev, v);
        currFinish = std::max<int64_t>(arr, prob_.customers[v].e) + prob_.customers[v].s;
        if (k > maxPos && currFinish == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currFinish;
        prev = v;
    }
    sol.completionTime = sol.finishTime[n - 1];
    updateMaxLatestStart(sol, minPos, maxPos);
}

bool LocalSearchEngine::runOrOptPass(Solution &sol, int segLen, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    const int n = prob_.n;
    if (n <= segLen || static_cast<int>(sol.route.size()) != n) return false;

    rebuildMaxLatestStart(sol);

    const int numStarts = n - segLen + 1;
    activeIndices_.resize(numStarts);
    for (int i = 0; i < numStarts; i++) activeIndices_[i] = i;

    const bool useCandidateFilter = (n > 300);
    if (useCandidateFilter) {
        for (int i = 0; i < n; i++) posOfNode_[sol.route[i]] = i;
    }

    bool anyImproved = false;
    int activeSize = numStarts;
    int stepCount = 0;

    while (activeSize > 0) {
        if ((++stepCount & 31) == 0 && timer.isTimeUp(timeLimitSec)) break;

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int fromPos = activeIndices_[pick];
        const int bFirst = sol.route[fromPos];
        const int bLast = sol.route[fromPos + segLen - 1];
        const int uPrev = (fromPos == 0) ? 0 : sol.route[fromPos - 1];

        const int64_t savingCut = (fromPos + segLen == n)
            ? static_cast<int64_t>(prob_.getTravel(uPrev, bFirst))
            : (static_cast<int64_t>(prob_.getTravel(uPrev, bFirst))
               + prob_.getTravel(bLast, sol.route[fromPos + segLen])
               - prob_.getTravel(uPrev, sol.route[fromPos + segLen]));

        bool moved = false;

        if (!useCandidateFilter) {
            const int64_t minLeaveBLast = tightE_[bLast] + prob_.customers[bLast].s;
            const int64_t maxStartBFirst = tightL_[bFirst] - prob_.customers[bFirst].s;

            for (int insBefore = fromPos - 1; insBefore >= 0; insBefore--) {
                const int v = sol.route[insBefore];
                if (minLeaveBLast > tightL_[v] - prob_.customers[v].s) break;
                if (!isCompatible(bLast, v)) continue;
                const int vPrev = (insBefore == 0) ? 0 : sol.route[insBefore - 1];
                if (!isCompatible(vPrev, bFirst)) continue;

                const int64_t addedIns = static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                                       + prob_.getTravel(bLast, v)
                                       - prob_.getTravel(vPrev, v);
                const int64_t delta = addedIns - savingCut;
                if (delta < 0 && isOrOptFeasible(sol, fromPos, segLen, insBefore)) {
                    applyOrOpt(sol, fromPos, segLen, insBefore, delta);
                    moved = true;
                    break;
                }
            }

            if (!moved) {
                for (int insBefore = fromPos + segLen + 1; insBefore <= n; insBefore++) {
                    const int vPrev = sol.route[insBefore - 1];
                    if (tightE_[vPrev] + prob_.customers[vPrev].s > maxStartBFirst) break;
                    if (!isCompatible(vPrev, bFirst)) continue;
                    if (insBefore < n && !isCompatible(bLast, sol.route[insBefore])) continue;

                    const int64_t addedIns = (insBefore == n)
                        ? static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                        : (static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                           + prob_.getTravel(bLast, sol.route[insBefore])
                           - prob_.getTravel(vPrev, sol.route[insBefore]));
                    const int64_t delta = addedIns - savingCut;
                    if (delta < 0 && isOrOptFeasible(sol, fromPos, segLen, insBefore)) {
                        applyOrOpt(sol, fromPos, segLen, insBefore, delta);
                        moved = true;
                        break;
                    }
                }
            }
        } else {
            for (int nb : candidates_[bFirst]) {
                const int nbPos = posOfNode_[nb];
                if (nbPos < 0 || (nbPos >= fromPos && nbPos < fromPos + segLen)) continue;

                const int trialSlots[2] = {nbPos, nbPos + 1};
                for (int insBefore : trialSlots) {
                    if (insBefore < 0 || insBefore > n) continue;
                    if (insBefore >= fromPos && insBefore <= fromPos + segLen) continue;

                    int64_t addedIns = 0;
                    if (insBefore < fromPos) {
                        const int v = sol.route[insBefore];
                        const int vPrev = (insBefore == 0) ? 0 : sol.route[insBefore - 1];
                        if (!isCompatible(vPrev, bFirst) || !isCompatible(bLast, v)) continue;
                        addedIns = static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                                 + prob_.getTravel(bLast, v)
                                 - prob_.getTravel(vPrev, v);
                    } else {
                        const int vPrev = sol.route[insBefore - 1];
                        if (!isCompatible(vPrev, bFirst)) continue;
                        if (insBefore < n && !isCompatible(bLast, sol.route[insBefore])) continue;
                        addedIns = (insBefore == n)
                            ? static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                            : (static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                               + prob_.getTravel(bLast, sol.route[insBefore])
                               - prob_.getTravel(vPrev, sol.route[insBefore]));
                    }

                    const int64_t delta = addedIns - savingCut;
                    if (delta < 0 && isOrOptFeasible(sol, fromPos, segLen, insBefore)) {
                        const int minP = (insBefore < fromPos) ? insBefore : fromPos;
                        const int maxP = (insBefore < fromPos) ? (fromPos + segLen - 1) : (insBefore - 1);
                        applyOrOpt(sol, fromPos, segLen, insBefore, delta);
                        for (int k = minP; k <= maxP; k++) {
                            posOfNode_[sol.route[k]] = k;
                        }
                        moved = true;
                        break;
                    }
                }
                if (moved) break;
            }
        }

        if (moved) {
            anyImproved = true;
            activeSize = numStarts;
        } else {
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
}

bool LocalSearchEngine::orOpt(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    bool imp2 = runOrOptPass(sol, 2, rng, timer, timeLimitSec);
    if (timer.isTimeUp(timeLimitSec)) return imp2;
    bool imp3 = runOrOptPass(sol, 3, rng, timer, timeLimitSec);
    return imp2 || imp3;
}

bool LocalSearchEngine::isSwapFeasible(const Solution &sol, int i, int j) const noexcept {
    if (i == j) return true;
    if (i > j) std::swap(i, j);
    const int n = prob_.n;

    int64_t currFinish = (i == 0) ? 0 : sol.finishTime[i - 1];
    int prev = (i == 0) ? 0 : sol.route[i - 1];

    auto stepTo = [&](int nextNode) noexcept -> bool {
        const int64_t arr = currFinish + prob_.getTravel(prev, nextNode);
        currFinish = std::max<int64_t>(arr, prob_.customers[nextNode].e) + prob_.customers[nextNode].s;
        prev = nextNode;
        return currFinish <= prob_.customers[nextNode].l;
    };

    if (!stepTo(sol.route[j])) return false;
    for (int k = i + 1; k < j; k++) {
        if (!stepTo(sol.route[k])) return false;
    }
    if (!stepTo(sol.route[i])) return false;

    if (j + 1 < n) {
        return currFinish + prob_.getTravel(prev, sol.route[j + 1]) <= maxLatestStart_[j + 1];
    }
    return true;
}

void LocalSearchEngine::applySwap(Solution &sol, int i, int j, int64_t deltaCost) noexcept {
    if (i == j) return;
    if (i > j) std::swap(i, j);
    const int n = prob_.n;

    std::swap(sol.route[i], sol.route[j]);
    sol.travelCost += deltaCost;

    int64_t currFinish = (i == 0) ? 0 : sol.finishTime[i - 1];
    int prev = (i == 0) ? 0 : sol.route[i - 1];
    for (int k = i; k < n; k++) {
        const int v = sol.route[k];
        const int64_t arr = currFinish + prob_.getTravel(prev, v);
        currFinish = std::max<int64_t>(arr, prob_.customers[v].e) + prob_.customers[v].s;
        if (k > j && currFinish == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currFinish;
        prev = v;
    }
    sol.completionTime = sol.finishTime[n - 1];
    updateMaxLatestStart(sol, i, j);
}

bool LocalSearchEngine::swapMoves(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    const int n = prob_.n;
    if (n <= 2 || static_cast<int>(sol.route.size()) != n) return false;

    rebuildMaxLatestStart(sol);

    activeIndices_.resize(n - 1);
    for (int i = 0; i < n - 1; i++) activeIndices_[i] = i;

    const bool useCandidateFilter = (n > 300);
    if (useCandidateFilter) {
        for (int i = 0; i < n; i++) posOfNode_[sol.route[i]] = i;
    }

    bool anyImproved = false;
    int activeSize = n - 1;
    int stepCount = 0;

    while (activeSize > 0) {
        if ((++stepCount & 31) == 0 && timer.isTimeUp(timeLimitSec)) break;

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int i = activeIndices_[pick];
        const int u = sol.route[i];
        const int prevI = (i == 0) ? 0 : sol.route[i - 1];

        bool improved = false;
        if (i + 1 < n && isCompatible(sol.route[i + 1], u)) {
            const int nextI = sol.route[i + 1];
            const int64_t oldI = static_cast<int64_t>(prob_.getTravel(prevI, u)) + prob_.getTravel(u, nextI);
            const int64_t maxStartU = tightL_[u] - prob_.customers[u].s;

            auto trySwapWithJ = [&](int j) -> bool {
                if (j <= i + 1 || j >= n) return false;
                const int prevJ = sol.route[j - 1];
                if (!isCompatible(prevJ, u)) return false;

                const int v = sol.route[j];
                if (!isCompatible(prevI, v) || !isCompatible(v, nextI)) return false;
                if (j + 1 < n && !isCompatible(u, sol.route[j + 1])) return false;

                const int64_t oldJ = static_cast<int64_t>(prob_.getTravel(prevJ, v))
                                   + ((j + 1 < n) ? prob_.getTravel(v, sol.route[j + 1]) : 0);
                const int64_t newI = static_cast<int64_t>(prob_.getTravel(prevI, v)) + prob_.getTravel(v, nextI);
                const int64_t newJ = static_cast<int64_t>(prob_.getTravel(prevJ, u))
                                   + ((j + 1 < n) ? prob_.getTravel(u, sol.route[j + 1]) : 0);

                const int64_t delta = (newI + newJ) - (oldI + oldJ);
                if (delta < 0 && isSwapFeasible(sol, i, j)) {
                    applySwap(sol, i, j, delta);
                    if (useCandidateFilter) {
                        posOfNode_[sol.route[i]] = i;
                        posOfNode_[sol.route[j]] = j;
                    }
                    return true;
                }
                return false;
            };

            if (!useCandidateFilter) {
                for (int j = i + 2; j < n; j++) {
                    const int prevJ = sol.route[j - 1];
                    if (tightE_[prevJ] + prob_.customers[prevJ].s > maxStartU) break;
                    if (trySwapWithJ(j)) {
                        improved = true;
                        break;
                    }
                }
            } else {
                for (int nb : candidates_[prevI]) {
                    if (trySwapWithJ(posOfNode_[nb])) {
                        improved = true;
                        break;
                    }
                }
                if (!improved) {
                    for (int nb : candidates_[u]) {
                        const int nbPos = posOfNode_[nb];
                        if (trySwapWithJ(nbPos + 1) || trySwapWithJ(nbPos - 1)) {
                            improved = true;
                            break;
                        }
                    }
                }
            }
        }

        if (improved) {
            anyImproved = true;
            activeSize = n - 1;
        } else {
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
}

void LocalSearchEngine::rebuildEdgePrefixes(const Solution &sol) noexcept {
    const int n = prob_.n;
    if (n <= 0) return;
    fwdEdgePrefix_.resize(n);
    revEdgePrefix_.resize(n);
    fwdEdgePrefix_[0] = 0;
    revEdgePrefix_[0] = 0;
    for (int k = 1; k < n; k++) {
        const int a = sol.route[k - 1];
        const int b = sol.route[k];
        fwdEdgePrefix_[k] = fwdEdgePrefix_[k - 1] + prob_.getTravel(a, b);
        revEdgePrefix_[k] = revEdgePrefix_[k - 1] + prob_.getTravel(b, a);
    }
}

int LocalSearchEngine::check2OptFeasibility(const Solution &sol, int l, int r) const noexcept {
    const int n = prob_.n;
    int64_t currFinish = (l == 0) ? 0 : sol.finishTime[l - 1];
    int prev = (l == 0) ? 0 : sol.route[l - 1];

    {
        const int v = sol.route[r];
        const int64_t arr = currFinish + prob_.getTravel(prev, v);
        currFinish = std::max<int64_t>(arr, prob_.customers[v].e) + prob_.customers[v].s;
        if (currFinish > prob_.customers[v].l) return -1;
        prev = v;
    }

    for (int k = r - 1; k >= l; k--) {
        const int v = sol.route[k];
        const int64_t arr = currFinish + prob_.getTravel(prev, v);
        currFinish = std::max<int64_t>(arr, prob_.customers[v].e) + prob_.customers[v].s;
        if (currFinish > prob_.customers[v].l) return -2;
        prev = v;
    }

    if (r + 1 < n && currFinish + prob_.getTravel(prev, sol.route[r + 1]) > maxLatestStart_[r + 1]) {
        return -3;
    }

    return 0;
}

void LocalSearchEngine::apply2Opt(Solution &sol, int l, int r, int64_t deltaCost) noexcept {
    const int n = prob_.n;
    std::reverse(sol.route.begin() + l, sol.route.begin() + (r + 1));
    sol.travelCost += deltaCost;

    int64_t currFinish = (l == 0) ? 0 : sol.finishTime[l - 1];
    int prev = (l == 0) ? 0 : sol.route[l - 1];
    for (int k = l; k < n; k++) {
        const int v = sol.route[k];
        const int64_t arr = currFinish + prob_.getTravel(prev, v);
        currFinish = std::max<int64_t>(arr, prob_.customers[v].e) + prob_.customers[v].s;
        if (k > r && currFinish == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currFinish;
        prev = v;
    }
    sol.completionTime = sol.finishTime[n - 1];
    updateMaxLatestStart(sol, l, r);

    const int startEdge = std::max(1, l);
    for (int k = startEdge; k < n; k++) {
        const int a = sol.route[k - 1];
        const int b = sol.route[k];
        fwdEdgePrefix_[k] = fwdEdgePrefix_[k - 1] + prob_.getTravel(a, b);
        revEdgePrefix_[k] = revEdgePrefix_[k - 1] + prob_.getTravel(b, a);
    }
}

bool LocalSearchEngine::twoOpt(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    const int n = prob_.n;
    if (n <= 2 || static_cast<int>(sol.route.size()) != n) return false;

    rebuildMaxLatestStart(sol);
    rebuildEdgePrefixes(sol);

    activeIndices_.resize(n - 1);
    for (int l = 0; l < n - 1; l++) activeIndices_[l] = l;

    bool anyImproved = false;
    int activeSize = n - 1;
    int stepCount = 0;

    while (activeSize > 0) {
        if ((++stepCount & 31) == 0 && timer.isTimeUp(timeLimitSec)) break;

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int l = activeIndices_[pick];
        const int prevL = (l == 0) ? 0 : sol.route[l - 1];
        const int first = sol.route[l];
        const int64_t oldLeft = prob_.getTravel(prevL, first);

        bool improved = false;
        for (int r = l + 1; r < n; r++) {
            const int last = sol.route[r];
            if (!isCompatible(last, sol.route[r - 1])) {
                break;
            }
            if (!isCompatible(prevL, last) || !isCompatible(last, first)) {
                continue;
            }
            if (r + 1 < n && !isCompatible(first, sol.route[r + 1])) {
                continue;
            }

            const int64_t newLeft = prob_.getTravel(prevL, last);
            const int64_t oldInternal = fwdEdgePrefix_[r] - fwdEdgePrefix_[l];
            const int64_t newInternal = revEdgePrefix_[r] - revEdgePrefix_[l];
            const int64_t oldRight = (r + 1 < n) ? prob_.getTravel(last, sol.route[r + 1]) : 0;
            const int64_t newRight = (r + 1 < n) ? prob_.getTravel(first, sol.route[r + 1]) : 0;

            const int64_t delta = (newLeft + newInternal + newRight)
                                - (oldLeft + oldInternal + oldRight);
            if (delta < 0) {
                const int status = check2OptFeasibility(sol, l, r);
                if (status == 0) {
                    apply2Opt(sol, l, r, delta);
                    improved = true;
                    break;
                }
            }
        }

        if (improved) {
            anyImproved = true;
            activeSize = n - 1;
        } else {
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
}

bool LocalSearchEngine::runVND(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    if (!sol.feasible || prob_.n <= 1) return false;
    if (static_cast<int>(sol.finishTime.size()) != prob_.n) {
        evaluateSolution(prob_, sol, false);
        if (!sol.feasible) return false;
    }

    const int64_t initialCost = sol.travelCost;
    bool keepGoing = true;

    while (keepGoing && !timer.isTimeUp(timeLimitSec)) {
        keepGoing = false;

        relocate(sol, rng, timer, timeLimitSec);
        if (timer.isTimeUp(timeLimitSec)) break;

        if (orOpt(sol, rng, timer, timeLimitSec)) {
            keepGoing = true;
        }
        if (timer.isTimeUp(timeLimitSec)) break;

        if (twoOpt(sol, rng, timer, timeLimitSec)) {
            keepGoing = true;
            continue;
        }
        if (timer.isTimeUp(timeLimitSec)) break;

        if (swapMoves(sol, rng, timer, timeLimitSec)) {
            keepGoing = true;
        }
    }

    return sol.travelCost < initialCost;
}

bool improveWithLocalSearch(const Problem &prob, Solution &sol, uint32_t seed, double timeLimitSec) {
    if (!sol.feasible) {
        evaluateSolution(prob, sol, true);
        if (!sol.feasible) return false;
    }
    Timer timer;
    std::mt19937 rng(seed);
    LocalSearchEngine engine(prob);
    return engine.runVND(sol, rng, timer, timeLimitSec);
}
