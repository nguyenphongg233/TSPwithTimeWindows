#include "local_search.hpp"
#include "evaluator.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace {
constexpr int64_t LS_INFEASIBLE_SLACK = -1000000000000000LL;
}

LocalSearchEngine::LocalSearchEngine(const Problem &prob,
                                     int candidateK,
                                     std::shared_ptr<SpatioTemporalGraph> sharedGraph)
    : prob_(prob),
      graph_(sharedGraph ? std::move(sharedGraph)
                         : std::make_shared<SpatioTemporalGraph>(prob, std::max(20, candidateK))),
      dlb_(static_cast<size_t>(prob.n + 1), 0),
      lastPolishedPred_(static_cast<size_t>(prob.n + 1), -1),
      lastPolishedSucc_(static_cast<size_t>(prob.n + 1), -1),
      posOfNode_(static_cast<size_t>(prob.n + 1), -1),
      maxLatestStart_(static_cast<size_t>(std::max(1, prob.n)), 0) {
    activeIndices_.reserve(static_cast<size_t>(std::max(1, prob.n)));
}

void LocalSearchEngine::resetDontLookBits() noexcept {
    std::fill(dlb_.begin(), dlb_.end(), 0);
    hasPolishedSignature_ = false;
}

void LocalSearchEngine::initSelectiveDLB(const Solution &sol) noexcept {
    const int n = prob_.n;
    selectiveCallCounter_++;
    if (!hasPolishedSignature_ || n <= 1500 || (selectiveCallCounter_ % 20 == 0) ||
        static_cast<int>(sol.route.size()) != n) {
        std::fill(dlb_.begin(), dlb_.end(), 0);
        return;
    }

    std::fill(dlb_.begin(), dlb_.end(), 1);
    for (int k = 0; k < n; k++) {
        const int u = sol.route[k];
        const int pred = (k == 0) ? 0 : sol.route[k - 1];
        const int succ = (k + 1 < n) ? sol.route[k + 1] : 0;
        if (lastPolishedPred_[u] != pred || lastPolishedSucc_[u] != succ) {
            dlb_[u] = 0;
            if (pred >= 1) dlb_[pred] = 0;
            if (succ >= 1) dlb_[succ] = 0;
        }
    }
}

void LocalSearchEngine::recordPolishedSignature(const Solution &sol) noexcept {
    const int n = prob_.n;
    if (n <= 1500 || static_cast<int>(sol.route.size()) != n) return;
    for (int k = 0; k < n; k++) {
        const int u = sol.route[k];
        lastPolishedPred_[u] = (k == 0) ? 0 : sol.route[k - 1];
        lastPolishedSucc_[u] = (k + 1 < n) ? sol.route[k + 1] : 0;
    }
    hasPolishedSignature_ = true;
}

void LocalSearchEngine::markNeighborsActive(int u) noexcept {
    if (u >= 1 && u <= prob_.n) {
        dlb_[u] = 0;
    }
}

void LocalSearchEngine::rebuildMaxLatestStart(const Solution &sol) noexcept {
    const int n = prob_.n;
    maxLatestStart_.resize(static_cast<size_t>(n));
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

    const int u = sol.route[fromPos];
    if (fromPos > 0) markNeighborsActive(sol.route[fromPos - 1]);
    if (fromPos + 1 < n) markNeighborsActive(sol.route[fromPos + 1]);
    markNeighborsActive(u);
    markNeighborsActive(sol.route[toPos]);
    if (toPos > 0) markNeighborsActive(sol.route[toPos - 1]);
    if (toPos + 1 < n) markNeighborsActive(sol.route[toPos + 1]);

    if (toPos > fromPos) {
        for (int k = fromPos; k < toPos; k++) {
            sol.route[k] = sol.route[k + 1];
        }
    } else {
        for (int k = fromPos; k > toPos; k--) {
            sol.route[k] = sol.route[k - 1];
        }
    }
    sol.route[toPos] = u;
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
        if (currFinish != sol.finishTime[k]) {
            markNeighborsActive(v);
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

    const bool useCandidateFilter = (n > 350);
    if (useCandidateFilter) {
        for (int i = 0; i < n; i++) posOfNode_[sol.route[i]] = i;
    }

    activeIndices_.clear();
    for (int i = 0; i < n; i++) {
        if (!useCandidateFilter || dlb_[sol.route[i]] == 0) {
            activeIndices_.push_back(i);
        }
    }

    bool anyImproved = false;
    int activeSize = static_cast<int>(activeIndices_.size());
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
            const int64_t minLeaveU = tightenedEarliest(u) + prob_.customers[u].s;
            const int64_t maxStartU = tightenedLatest(u) - prob_.customers[u].s;

            for (int toPos = fromPos - 1; toPos >= 0; toPos--) {
                const int v = sol.route[toPos];
                if (minLeaveU > tightenedLatest(v) - prob_.customers[v].s) break;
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
                    if (tightenedEarliest(v) + prob_.customers[v].s > maxStartU) break;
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
            auto tryTargetPos = [&](int toPos) -> bool {
                if (toPos == fromPos || toPos < 0 || toPos >= n) return false;
                int64_t addedInsert = 0;
                if (toPos < fromPos) {
                    const int v = sol.route[toPos];
                    const int vPrev = (toPos == 0) ? 0 : sol.route[toPos - 1];
                    if (!isCompatible(vPrev, u) || !isCompatible(u, v)) return false;
                    addedInsert = static_cast<int64_t>(prob_.getTravel(vPrev, u))
                                + prob_.getTravel(u, v)
                                - prob_.getTravel(vPrev, v);
                } else {
                    const int v = sol.route[toPos];
                    if (!isCompatible(v, u)) return false;
                    if (toPos + 1 < n && !isCompatible(u, sol.route[toPos + 1])) return false;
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
                    return true;
                }
                return false;
            };

            for (int succ : graph_->outCandidates(u)) {
                const int nbPos = posOfNode_[succ];
                if (nbPos < 0 || nbPos == fromPos) continue;
                const int toPos = (nbPos < fromPos) ? nbPos : (nbPos - 1);
                if (tryTargetPos(toPos)) {
                    moved = true;
                    break;
                }
            }

            if (!moved) {
                for (int pred : graph_->inCandidates(u)) {
                    const int nbPos = (pred == 0) ? -1 : posOfNode_[pred];
                    if (pred != 0 && nbPos < 0) continue;
                    const int toPos = (nbPos < fromPos) ? (nbPos + 1) : nbPos;
                    if (tryTargetPos(toPos)) {
                        moved = true;
                        break;
                    }
                }
            }
        }

        if (moved) {
            anyImproved = true;
            activeIndices_.clear();
            for (int i = 0; i < n; i++) {
                if (!useCandidateFilter || dlb_[sol.route[i]] == 0) {
                    activeIndices_.push_back(i);
                }
            }
            activeSize = static_cast<int>(activeIndices_.size());
        } else {
            dlb_[u] = 1;
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
}

bool LocalSearchEngine::isOrOptFeasible(const Solution &sol, int fromPos, int segLen, int insBefore, bool revBlock) const noexcept {
    const int n = prob_.n;
    auto stepTo = [&](int &prevNode, int nextNode, int64_t &currFinish) noexcept -> bool {
        const int64_t arr = currFinish + prob_.getTravel(prevNode, nextNode);
        currFinish = std::max<int64_t>(arr, prob_.customers[nextNode].e) + prob_.customers[nextNode].s;
        prevNode = nextNode;
        return currFinish <= prob_.customers[nextNode].l;
    };

    auto stepBlock = [&](int &prevNode, int64_t &currFinish) noexcept -> bool {
        if (!revBlock) {
            for (int k = fromPos; k < fromPos + segLen; k++) {
                if (!stepTo(prevNode, sol.route[k], currFinish)) return false;
            }
        } else {
            for (int k = fromPos + segLen - 1; k >= fromPos; k--) {
                if (!stepTo(prevNode, sol.route[k], currFinish)) return false;
            }
        }
        return true;
    };

    if (insBefore < fromPos) {
        int64_t currFinish = (insBefore == 0) ? 0 : sol.finishTime[insBefore - 1];
        int prev = (insBefore == 0) ? 0 : sol.route[insBefore - 1];

        if (!stepBlock(prev, currFinish)) return false;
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
        if (!stepBlock(prev, currFinish)) return false;
        if (insBefore < n) {
            return currFinish + prob_.getTravel(prev, sol.route[insBefore]) <= maxLatestStart_[insBefore];
        }
    }
    return true;
}

void LocalSearchEngine::applyOrOpt(Solution &sol, int fromPos, int segLen, int insBefore, int64_t deltaCost, bool revBlock) noexcept {
    const int n = prob_.n;
    if (fromPos > 0) markNeighborsActive(sol.route[fromPos - 1]);
    if (fromPos + segLen < n) markNeighborsActive(sol.route[fromPos + segLen]);
    markNeighborsActive(sol.route[fromPos]);
    markNeighborsActive(sol.route[fromPos + segLen - 1]);
    if (insBefore > 0) markNeighborsActive(sol.route[insBefore - 1]);
    if (insBefore < n) markNeighborsActive(sol.route[insBefore]);

    if (revBlock) {
        std::reverse(sol.route.begin() + fromPos, sol.route.begin() + fromPos + segLen);
    }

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
        if (currFinish != sol.finishTime[k]) {
            markNeighborsActive(v);
        }
        sol.finishTime[k] = currFinish;
        prev = v;
    }
    sol.completionTime = sol.finishTime[n - 1];
    updateMaxLatestStart(sol, minPos, maxPos);
}

bool LocalSearchEngine::runOrOptPass(Solution &sol,
                                     int segLen,
                                     bool allowReverse,
                                     std::mt19937 &rng,
                                     const Timer &timer,
                                     double timeLimitSec) {
    const int n = prob_.n;
    if (n <= segLen || static_cast<int>(sol.route.size()) != n) return false;

    rebuildMaxLatestStart(sol);

    const bool useCandidateFilter = (n > 350);
    if (useCandidateFilter) {
        for (int i = 0; i < n; i++) posOfNode_[sol.route[i]] = i;
    }

    const int numStarts = n - segLen + 1;
    activeIndices_.clear();
    for (int i = 0; i < numStarts; i++) {
        if (!useCandidateFilter || dlb_[sol.route[i]] == 0 || dlb_[sol.route[i + segLen - 1]] == 0) {
            activeIndices_.push_back(i);
        }
    }

    bool anyImproved = false;
    int activeSize = static_cast<int>(activeIndices_.size());
    int stepCount = 0;

    while (activeSize > 0) {
        if ((++stepCount & 31) == 0 && timer.isTimeUp(timeLimitSec)) break;

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int fromPos = activeIndices_[pick];
        const int rawFirst = sol.route[fromPos];
        const int rawLast = sol.route[fromPos + segLen - 1];
        const int uPrev = (fromPos == 0) ? 0 : sol.route[fromPos - 1];

        int64_t fwdInternal = 0;
        int64_t revInternal = 0;
        bool revInternalCompat = allowReverse && (segLen <= 3);
        for (int k = fromPos; k + 1 < fromPos + segLen; k++) {
            fwdInternal += prob_.getTravel(sol.route[k], sol.route[k + 1]);
            if (revInternalCompat) {
                if (!isCompatible(sol.route[k + 1], sol.route[k])) {
                    revInternalCompat = false;
                } else {
                    revInternal += prob_.getTravel(sol.route[k + 1], sol.route[k]);
                }
            }
        }

        const int64_t savingCut = (fromPos + segLen == n)
            ? static_cast<int64_t>(prob_.getTravel(uPrev, rawFirst))
            : (static_cast<int64_t>(prob_.getTravel(uPrev, rawFirst))
               + prob_.getTravel(rawLast, sol.route[fromPos + segLen])
               - prob_.getTravel(uPrev, sol.route[fromPos + segLen]));

        bool moved = false;

        for (int orient = 0; orient < (revInternalCompat ? 2 : 1) && !moved; orient++) {
            const bool revB = (orient == 1);
            const int bFirst = revB ? rawLast : rawFirst;
            const int bLast = revB ? rawFirst : rawLast;
            const int64_t internalDelta = revB ? (revInternal - fwdInternal) : 0;

            if (!useCandidateFilter) {
                const int64_t minLeaveBLast = tightenedEarliest(bLast) + prob_.customers[bLast].s;
                const int64_t maxStartBFirst = tightenedLatest(bFirst) - prob_.customers[bFirst].s;

                for (int insBefore = fromPos - 1; insBefore >= 0; insBefore--) {
                    const int v = sol.route[insBefore];
                    if (minLeaveBLast > tightenedLatest(v) - prob_.customers[v].s) break;
                    if (!isCompatible(bLast, v)) continue;
                    const int vPrev = (insBefore == 0) ? 0 : sol.route[insBefore - 1];
                    if (!isCompatible(vPrev, bFirst)) continue;

                    const int64_t addedIns = static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                                           + prob_.getTravel(bLast, v)
                                           - prob_.getTravel(vPrev, v);
                    const int64_t delta = addedIns + internalDelta - savingCut;
                    if (delta < 0 && isOrOptFeasible(sol, fromPos, segLen, insBefore, revB)) {
                        applyOrOpt(sol, fromPos, segLen, insBefore, delta, revB);
                        moved = true;
                        break;
                    }
                }

                if (!moved) {
                    for (int insBefore = fromPos + segLen + 1; insBefore <= n; insBefore++) {
                        const int vPrev = sol.route[insBefore - 1];
                        if (tightenedEarliest(vPrev) + prob_.customers[vPrev].s > maxStartBFirst) break;
                        if (!isCompatible(vPrev, bFirst)) continue;
                        if (insBefore < n && !isCompatible(bLast, sol.route[insBefore])) continue;

                        const int64_t addedIns = (insBefore == n)
                            ? static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                            : (static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                               + prob_.getTravel(bLast, sol.route[insBefore])
                               - prob_.getTravel(vPrev, sol.route[insBefore]));
                        const int64_t delta = addedIns + internalDelta - savingCut;
                        if (delta < 0 && isOrOptFeasible(sol, fromPos, segLen, insBefore, revB)) {
                            applyOrOpt(sol, fromPos, segLen, insBefore, delta, revB);
                            moved = true;
                            break;
                        }
                    }
                }
            } else {
                auto trySlot = [&](int insBefore) -> bool {
                    if (insBefore < 0 || insBefore > n) return false;
                    if (insBefore >= fromPos && insBefore <= fromPos + segLen) return false;

                    int64_t addedIns = 0;
                    if (insBefore < fromPos) {
                        const int v = sol.route[insBefore];
                        const int vPrev = (insBefore == 0) ? 0 : sol.route[insBefore - 1];
                        if (!isCompatible(vPrev, bFirst) || !isCompatible(bLast, v)) return false;
                        addedIns = static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                                 + prob_.getTravel(bLast, v)
                                 - prob_.getTravel(vPrev, v);
                    } else {
                        const int vPrev = sol.route[insBefore - 1];
                        if (!isCompatible(vPrev, bFirst)) return false;
                        if (insBefore < n && !isCompatible(bLast, sol.route[insBefore])) return false;
                        addedIns = (insBefore == n)
                            ? static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                            : (static_cast<int64_t>(prob_.getTravel(vPrev, bFirst))
                               + prob_.getTravel(bLast, sol.route[insBefore])
                               - prob_.getTravel(vPrev, sol.route[insBefore]));
                    }

                    const int64_t delta = addedIns + internalDelta - savingCut;
                    if (delta < 0 && isOrOptFeasible(sol, fromPos, segLen, insBefore, revB)) {
                        const int minP = (insBefore < fromPos) ? insBefore : fromPos;
                        const int maxP = (insBefore < fromPos) ? (fromPos + segLen - 1) : (insBefore - 1);
                        applyOrOpt(sol, fromPos, segLen, insBefore, delta, revB);
                        for (int k = minP; k <= maxP; k++) {
                            posOfNode_[sol.route[k]] = k;
                        }
                        return true;
                    }
                    return false;
                };

                for (int succ : graph_->outCandidates(bLast)) {
                    const int nbPos = posOfNode_[succ];
                    if (nbPos < 0) continue;
                    if (trySlot(nbPos)) {
                        moved = true;
                        break;
                    }
                }
                if (!moved) {
                    for (int pred : graph_->inCandidates(bFirst)) {
                        const int nbPos = (pred == 0) ? -1 : posOfNode_[pred];
                        if (pred != 0 && nbPos < 0) continue;
                        if (trySlot(nbPos + 1)) {
                            moved = true;
                            break;
                        }
                    }
                }
            }
        }

        if (moved) {
            anyImproved = true;
            activeIndices_.clear();
            for (int i = 0; i < numStarts; i++) {
                if (!useCandidateFilter || dlb_[sol.route[i]] == 0 || dlb_[sol.route[i + segLen - 1]] == 0) {
                    activeIndices_.push_back(i);
                }
            }
            activeSize = static_cast<int>(activeIndices_.size());
        } else {
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
}

bool LocalSearchEngine::orOpt(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    const bool allowRev = (prob_.n <= 350);
    bool imp2 = runOrOptPass(sol, 2, allowRev, rng, timer, timeLimitSec);
    if (timer.isTimeUp(timeLimitSec)) return imp2;
    bool imp3 = runOrOptPass(sol, 3, allowRev, rng, timer, timeLimitSec);
    if (timer.isTimeUp(timeLimitSec)) return imp2 || imp3;
    bool imp4 = false;
    if (prob_.n <= 450) {
        imp4 = runOrOptPass(sol, 4, false, rng, timer, timeLimitSec);
    }
    return imp2 || imp3 || imp4;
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

    markNeighborsActive(sol.route[i]);
    markNeighborsActive(sol.route[j]);
    if (i > 0) markNeighborsActive(sol.route[i - 1]);
    if (i + 1 < n) markNeighborsActive(sol.route[i + 1]);
    if (j > 0) markNeighborsActive(sol.route[j - 1]);
    if (j + 1 < n) markNeighborsActive(sol.route[j + 1]);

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
        if (currFinish != sol.finishTime[k]) {
            markNeighborsActive(v);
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

    const bool useCandidateFilter = (n > 350);
    if (useCandidateFilter) {
        for (int i = 0; i < n; i++) posOfNode_[sol.route[i]] = i;
    }

    activeIndices_.clear();
    for (int i = 0; i < n - 1; i++) {
        if (!useCandidateFilter || dlb_[sol.route[i]] == 0) {
            activeIndices_.push_back(i);
        }
    }

    bool anyImproved = false;
    int activeSize = static_cast<int>(activeIndices_.size());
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
            const int64_t maxStartU = tightenedLatest(u) - prob_.customers[u].s;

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
                    if (tightenedEarliest(prevJ) + prob_.customers[prevJ].s > maxStartU) break;
                    if (trySwapWithJ(j)) {
                        improved = true;
                        break;
                    }
                }
            } else {
                for (int nb : graph_->outCandidates(prevI)) {
                    if (trySwapWithJ(posOfNode_[nb])) {
                        improved = true;
                        break;
                    }
                }
                if (!improved) {
                    for (int nb : graph_->outCandidates(u)) {
                        const int nbPos = posOfNode_[nb];
                        if (nbPos > 0 && trySwapWithJ(nbPos - 1)) {
                            improved = true;
                            break;
                        }
                    }
                }
            }
        }

        if (improved) {
            anyImproved = true;
            activeIndices_.clear();
            for (int k = 0; k < n - 1; k++) {
                if (!useCandidateFilter || dlb_[sol.route[k]] == 0) {
                    activeIndices_.push_back(k);
                }
            }
            activeSize = static_cast<int>(activeIndices_.size());
        } else {
            activeSize--;
            std::swap(activeIndices_[pick], activeIndices_[activeSize]);
        }
    }

    return anyImproved;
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
    markNeighborsActive(sol.route[l]);
    markNeighborsActive(sol.route[r]);
    if (l > 0) markNeighborsActive(sol.route[l - 1]);
    if (r + 1 < n) markNeighborsActive(sol.route[r + 1]);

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
        if (currFinish != sol.finishTime[k]) {
            markNeighborsActive(v);
        }
        sol.finishTime[k] = currFinish;
        prev = v;
    }
    sol.completionTime = sol.finishTime[n - 1];
    updateMaxLatestStart(sol, l, r);
}

bool LocalSearchEngine::twoOpt(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec) {
    const int n = prob_.n;
    if (n <= 2 || static_cast<int>(sol.route.size()) != n) return false;

    rebuildMaxLatestStart(sol);
    const bool useSelective = (n > 350);

    activeIndices_.clear();
    for (int l = 0; l < n - 1; l++) {
        if (!useSelective || dlb_[sol.route[l]] == 0) {
            activeIndices_.push_back(l);
        }
    }

    bool anyImproved = false;
    int activeSize = static_cast<int>(activeIndices_.size());
    int stepCount = 0;

    while (activeSize > 0) {
        if ((++stepCount & 31) == 0 && timer.isTimeUp(timeLimitSec)) break;

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int l = activeIndices_[pick];
        const int prevL = (l == 0) ? 0 : sol.route[l - 1];
        const int first = sol.route[l];
        const int64_t oldLeft = prob_.getTravel(prevL, first);

        int64_t oldInternal = 0;
        int64_t newInternal = 0;
        bool improved = false;

        for (int r = l + 1; r < n; r++) {
            const int prevR = sol.route[r - 1];
            const int last = sol.route[r];
            if (!isCompatible(last, prevR)) {
                break;
            }
            oldInternal += prob_.getTravel(prevR, last);
            newInternal += prob_.getTravel(last, prevR);

            if (!isCompatible(prevL, last) || !isCompatible(last, first)) {
                continue;
            }
            if (r + 1 < n && !isCompatible(first, sol.route[r + 1])) {
                continue;
            }

            const int64_t newLeft = prob_.getTravel(prevL, last);
            const int64_t oldRight = (r + 1 < n) ? prob_.getTravel(last, sol.route[r + 1]) : 0;
            const int64_t newRight = (r + 1 < n) ? prob_.getTravel(first, sol.route[r + 1]) : 0;

            const int64_t delta = (newLeft + newInternal + newRight)
                                - (oldLeft + oldInternal + oldRight);
            if (delta < 0) {
                if (check2OptFeasibility(sol, l, r) == 0) {
                    apply2Opt(sol, l, r, delta);
                    improved = true;
                    break;
                }
            }
        }

        if (improved) {
            anyImproved = true;
            activeIndices_.clear();
            for (int k = 0; k < n - 1; k++) {
                if (!useSelective || dlb_[sol.route[k]] == 0) {
                    activeIndices_.push_back(k);
                }
            }
            activeSize = static_cast<int>(activeIndices_.size());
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

    initSelectiveDLB(sol);
    const int64_t initialCost = sol.travelCost;
    bool keepGoing = true;

    while (keepGoing && !timer.isTimeUp(timeLimitSec)) {
        keepGoing = false;

        relocate(sol, rng, timer, timeLimitSec);
        if (timer.isTimeUp(timeLimitSec)) break;

        if (orOpt(sol, rng, timer, timeLimitSec)) {
            keepGoing = true;
            continue;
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
        if (timer.isTimeUp(timeLimitSec)) break;

    }

    if (!timer.isTimeUp(timeLimitSec)) {
        recordPolishedSignature(sol);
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
