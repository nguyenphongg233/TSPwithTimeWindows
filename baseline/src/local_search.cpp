#include "local_search.hpp"
#include <algorithm>
#include <utility>

namespace baseline {


Local1Shift::Local1Shift(const Instance &inst) : inst_(inst) {
    candidatePositions_.reserve(inst.n);
}

bool Local1Shift::isShiftFeasible(const Instance &inst,
                                  const RouteSolution &sol,
                                  int fromPos,
                                  int toPos) noexcept {
    if (fromPos == toPos) return true;
    const int n = inst.n;

    auto advanceStep = [&](int prevNode, int nextNode, int64_t &currFinish) noexcept -> bool {
        const int64_t arrival = currFinish + inst.travel(prevNode, nextNode);
        const int64_t start = std::max<int64_t>(arrival, inst.earliest[nextNode]);
        currFinish = start + inst.service[nextNode];
        return currFinish <= inst.latest[nextNode];
    };

    if (toPos < fromPos) {
        int64_t currFinish = sol.finishTime[toPos - 1];
        int prev = sol.tour[toPos - 1];
        const int moved = sol.tour[fromPos];

        if (!advanceStep(prev, moved, currFinish)) return false;
        prev = moved;

        for (int k = toPos; k < fromPos; k++) {
            const int v = sol.tour[k];
            if (!advanceStep(prev, v, currFinish)) return false;
            prev = v;
        }

        for (int k = fromPos + 1; k <= n; k++) {
            const int v = sol.tour[k];
            if (!advanceStep(prev, v, currFinish)) return false;
            if (currFinish <= sol.finishTime[k]) return true;
            prev = v;
        }
    } else {
        int64_t currFinish = sol.finishTime[fromPos - 1];
        int prev = sol.tour[fromPos - 1];
        const int moved = sol.tour[fromPos];

        for (int k = fromPos + 1; k <= toPos; k++) {
            const int v = sol.tour[k];
            if (!advanceStep(prev, v, currFinish)) return false;
            prev = v;
        }

        if (!advanceStep(prev, moved, currFinish)) return false;
        prev = moved;

        for (int k = toPos + 1; k <= n; k++) {
            const int v = sol.tour[k];
            if (!advanceStep(prev, v, currFinish)) return false;
            if (currFinish <= sol.finishTime[k]) return true;
            prev = v;
        }
    }

    return true;
}

void Local1Shift::applyFeasibleShift(const Instance &inst,
                                     RouteSolution &sol,
                                     int fromPos,
                                     int toPos,
                                     int64_t deltaCost) noexcept {
    if (fromPos == toPos) return;
    const int n = inst.n;
    const int minPos = std::min(fromPos, toPos);
    const int maxPos = std::max(fromPos, toPos);

    apply1ShiftMove(sol.tour, fromPos, toPos);
    sol.travelCost += deltaCost;

    int64_t currFinish = sol.finishTime[minPos - 1];
    for (int k = minPos; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        const int64_t arrival = currFinish + inst.travel(u, v);
        currFinish = std::max<int64_t>(arrival, inst.earliest[v]) + inst.service[v];
        if (k > maxPos && currFinish == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currFinish;
    }
    sol.completionTime = sol.finishTime[n];
}

int Local1Shift::tryImprovePosition(RouteSolution &sol, int fromPos) noexcept {
    const int n = inst_.n;
    const int u = sol.tour[fromPos];
    const int uPrev = sol.tour[fromPos - 1];

    int64_t savingRemove = 0;
    if (fromPos < n) {
        const int uNext = sol.tour[fromPos + 1];
        savingRemove = static_cast<int64_t>(inst_.travel(uPrev, u))
                     + inst_.travel(u, uNext)
                     - inst_.travel(uPrev, uNext);
    } else {
        savingRemove = inst_.travel(uPrev, u);
    }

    for (int toPos = fromPos - 1; toPos >= 1; toPos--) {
        const int v = sol.tour[toPos];
        if (!inst_.isCompatible(u, v)) {
            break;
        }
        const int vPrev = sol.tour[toPos - 1];
        const int64_t addedInsert = static_cast<int64_t>(inst_.travel(vPrev, u))
                                  + inst_.travel(u, v)
                                  - inst_.travel(vPrev, v);
        const int64_t deltaCost = addedInsert - savingRemove;
        if (deltaCost < 0 && isShiftFeasible(inst_, sol, fromPos, toPos)) {
            applyFeasibleShift(inst_, sol, fromPos, toPos, deltaCost);
            return toPos;
        }
    }

    for (int toPos = fromPos + 1; toPos <= n; toPos++) {
        const int v = sol.tour[toPos];
        if (!inst_.isCompatible(v, u)) {
            break;
        }
        int64_t addedInsert = 0;
        if (toPos < n) {
            const int vNext = sol.tour[toPos + 1];
            addedInsert = static_cast<int64_t>(inst_.travel(v, u))
                        + inst_.travel(u, vNext)
                        - inst_.travel(v, vNext);
        } else {
            addedInsert = inst_.travel(v, u);
        }
        const int64_t deltaCost = addedInsert - savingRemove;
        if (deltaCost < 0 && isShiftFeasible(inst_, sol, fromPos, toPos)) {
            applyFeasibleShift(inst_, sol, fromPos, toPos, deltaCost);
            return toPos;
        }
    }

    return -1;
}

void Local1Shift::improve(RouteSolution &sol,
                          std::mt19937 &rng,
                          const WallTimer &timer,
                          double timeLimitSec) {
    const int n = inst_.n;
    if (n <= 1) return;

    candidatePositions_.resize(n);
    for (int i = 0; i < n; i++) {
        candidatePositions_[i] = i + 1;
    }

    int activeSize = n;
    int stepCounter = 0;
    while (activeSize > 0) {
        if ((++stepCounter & 31) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
            break;
        }

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int fromPos = candidatePositions_[pick];

        if (tryImprovePosition(sol, fromPos) != -1) {
            activeSize = n;
        } else {
            activeSize--;
            std::swap(candidatePositions_[pick], candidatePositions_[activeSize]);
        }
    }
}


Local2Opt::Local2Opt(const Instance &inst)
    : inst_(inst),
      fwdCostPrefix_(inst.n + 1, 0),
      revCostPrefix_(inst.n + 1, 0) {
    if (inst.n >= 2) {
        candidateCuts_.reserve(inst.n - 1);
    }
}

void Local2Opt::rebuildEdgeCostPrefixes(const RouteSolution &sol) noexcept {
    const int n = inst_.n;
    fwdCostPrefix_[0] = 0;
    revCostPrefix_[0] = 0;
    for (int k = 1; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        fwdCostPrefix_[k] = fwdCostPrefix_[k - 1] + inst_.travel(u, v);
        revCostPrefix_[k] = revCostPrefix_[k - 1] + inst_.travel(v, u);
    }
}

int Local2Opt::check2OptFeasibility(const RouteSolution &sol, int i, int j) const noexcept {
    const int n = inst_.n;
    int64_t currFinish = sol.finishTime[i];
    int prev = sol.tour[i];

    {
        const int v = sol.tour[j];
        const int64_t arrival = currFinish + inst_.travel(prev, v);
        currFinish = std::max<int64_t>(arrival, inst_.earliest[v]) + inst_.service[v];
        if (currFinish > inst_.latest[v]) return -1;
        prev = v;
    }

    for (int k = j - 1; k >= i + 1; k--) {
        const int v = sol.tour[k];
        const int64_t arrival = currFinish + inst_.travel(prev, v);
        currFinish = std::max<int64_t>(arrival, inst_.earliest[v]) + inst_.service[v];
        if (currFinish > inst_.latest[v]) return -2;
        prev = v;
    }

    for (int k = j + 1; k <= n; k++) {
        const int v = sol.tour[k];
        const int64_t arrival = currFinish + inst_.travel(prev, v);
        currFinish = std::max<int64_t>(arrival, inst_.earliest[v]) + inst_.service[v];
        if (currFinish > inst_.latest[v]) return -3;
        if (currFinish <= sol.finishTime[k]) return 0;
        prev = v;
    }

    return 0;
}

void Local2Opt::applyFeasible2Opt(RouteSolution &sol, int i, int j, int64_t deltaCost) noexcept {
    const int n = inst_.n;
    std::reverse(sol.tour.begin() + (i + 1), sol.tour.begin() + (j + 1));
    sol.travelCost += deltaCost;

    int64_t currFinish = sol.finishTime[i];
    for (int k = i + 1; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        const int64_t arrival = currFinish + inst_.travel(u, v);
        currFinish = std::max<int64_t>(arrival, inst_.earliest[v]) + inst_.service[v];
        if (k > j && currFinish == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currFinish;
    }
    sol.completionTime = sol.finishTime[n];

    for (int k = i + 1; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        fwdCostPrefix_[k] = fwdCostPrefix_[k - 1] + inst_.travel(u, v);
        revCostPrefix_[k] = revCostPrefix_[k - 1] + inst_.travel(v, u);
    }
}

void Local2Opt::improve(RouteSolution &sol,
                        std::mt19937 &rng,
                        const WallTimer &timer,
                        double timeLimitSec) {
    const int n = inst_.n;
    if (n <= 2) return;

    rebuildEdgeCostPrefixes(sol);

    const int totalCuts = n - 1;
    candidateCuts_.resize(totalCuts);
    for (int idx = 0; idx < totalCuts; idx++) {
        candidateCuts_[idx] = idx;
    }

    int activeSize = totalCuts;
    int stepCounter = 0;
    while (activeSize > 0) {
        if ((++stepCounter & 31) == 0 && timer.elapsedSeconds() >= timeLimitSec) {
            break;
        }

        const int pick = static_cast<int>(rng() % static_cast<uint32_t>(activeSize));
        const int i = candidateCuts_[pick];

        const int n1 = sol.tour[i];
        const int n2 = sol.tour[i + 1];
        const int64_t oldLeft = inst_.travel(n1, n2);

        bool improved = false;
        for (int j = i + 2; j <= n; j++) {
            const int n3 = sol.tour[j];
            if (!inst_.isCompatible(n3, n2)) {
                break;
            }

            const int64_t newLeft = inst_.travel(n1, n3);
            const int64_t oldInternal = fwdCostPrefix_[j] - fwdCostPrefix_[i + 1];
            const int64_t newInternal = revCostPrefix_[j] - revCostPrefix_[i + 1];

            int64_t oldRight = 0;
            int64_t newRight = 0;
            if (j < n) {
                const int n4 = sol.tour[j + 1];
                oldRight = inst_.travel(n3, n4);
                newRight = inst_.travel(n2, n4);
            }

            const int64_t deltaCost = (newLeft + newInternal + newRight)
                                    - (oldLeft + oldInternal + oldRight);
            if (deltaCost < 0) {
                const int status = check2OptFeasibility(sol, i, j);
                if (status == 0) {
                    applyFeasible2Opt(sol, i, j, deltaCost);
                    improved = true;
                    break;
                } else if (status == -2) {
                    break;
                }
            }
        }

        if (improved) {
            activeSize = totalCuts;
        } else {
            activeSize--;
            std::swap(candidateCuts_[pick], candidateCuts_[activeSize]);
        }
    }
}


LocalVND::LocalVND(const Instance &inst)
    : shiftSearch_(inst),
      twoOptSearch_(inst) {}

void LocalVND::improve(RouteSolution &sol,
                       std::mt19937 &rng,
                       const WallTimer &timer,
                       double timeLimitSec) {
    int64_t bestCost = sol.travelCost;
    bool improved = true;

    while (improved && timer.elapsedSeconds() < timeLimitSec) {
        improved = false;

        shiftSearch_.improve(sol, rng, timer, timeLimitSec);
        if (sol.travelCost < bestCost) {
            bestCost = sol.travelCost;
        }

        if (timer.elapsedSeconds() >= timeLimitSec) break;

        twoOptSearch_.improve(sol, rng, timer, timeLimitSec);
        if (sol.travelCost < bestCost) {
            bestCost = sol.travelCost;
            improved = true;
        }
    }
}

}
