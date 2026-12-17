#include "sa_solver.hpp"
#include "init_heuristic.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <random>
#include <vector>

namespace metaheuristics {

namespace {

enum class MoveType : int {
    Relocate = 0,
    Swap = 1,
    TwoOpt = 2,
    OrOpt2 = 3
};

struct SAMove {
    MoveType type = MoveType::Relocate;
    int a = 1;
    int b = 1;
};

void buildPosOfNode(const RouteSolution &sol, std::vector<int> &posOfNode) {
    const int n = static_cast<int>(sol.tour.size()) - 1;
    posOfNode.assign(n + 1, 0);
    for (int k = 1; k <= n; k++) {
        posOfNode[sol.tour[k]] = k;
    }
}

void buildPrefixPenalty(const Instance &inst,
                        const RouteSolution &sol,
                        std::vector<int64_t> &prefixPen) {
    const int n = inst.n;
    prefixPen.resize(n + 1);
    prefixPen[0] = 0;
    for (int k = 1; k <= n; k++) {
        const int v = sol.tour[k];
        const int64_t tard = std::max<int64_t>(0, sol.finishTime[k] - inst.latest[v]);
        prefixPen[k] = prefixPen[k - 1] + tard;
    }
}

void applyMoveToTour(std::vector<int> &tour, const SAMove &mv) noexcept {
    if (mv.type == MoveType::Relocate) {
        const int node = tour[mv.a];
        if (mv.a < mv.b) {
            for (int k = mv.a; k < mv.b; k++) tour[k] = tour[k + 1];
            tour[mv.b] = node;
        } else {
            for (int k = mv.a; k > mv.b; k--) tour[k] = tour[k - 1];
            tour[mv.b] = node;
        }
    } else if (mv.type == MoveType::Swap) {
        std::swap(tour[mv.a], tour[mv.b]);
    } else if (mv.type == MoveType::TwoOpt) {
        std::reverse(tour.begin() + mv.a, tour.begin() + mv.b + 1);
    } else {
        // OrOpt2: move block [a, a+1] to start at position b (in the resulting tour).
        const int u1 = tour[mv.a];
        const int u2 = tour[mv.a + 1];
        if (mv.a < mv.b) {
            for (int k = mv.a; k < mv.b; k++) tour[k] = tour[k + 2];
            tour[mv.b] = u1;
            tour[mv.b + 1] = u2;
        } else {
            for (int k = mv.a + 1; k > mv.b + 1; k--) tour[k] = tour[k - 2];
            tour[mv.b] = u1;
            tour[mv.b + 1] = u2;
        }
    }
}

int moveMinPos(const SAMove &mv) noexcept {
    return std::min(mv.a, mv.b);
}

int moveMaxAffectedPos(const SAMove &mv) noexcept {
    if (mv.type == MoveType::OrOpt2) {
        return std::max(mv.a, mv.b) + 1;
    }
    return std::max(mv.a, mv.b);
}

// Computes exact new travelCost and penalty after applying `mv` to `workTour` (which starts as a copy of `curr.tour`),
// using O(1) prefix penalty before `minPos` and early-exit once finishTime matches `curr.finishTime` past `maxPos`.
MoveEval evaluateCandidateMove(const Instance &inst,
                               const RouteSolution &curr,
                               const std::vector<int64_t> &prefixPen,
                               std::vector<int> &workTour,
                               const SAMove &mv) noexcept {
    const int n = inst.n;
    const int minPos = moveMinPos(mv);
    const int maxPos = moveMaxAffectedPos(mv);

    // Copy only the affected segment [minPos..maxPos] into workTour, apply move locally.
    for (int k = minPos; k <= maxPos; k++) {
        workTour[k] = curr.tour[k];
    }
    applyMoveToTour(workTour, mv);

    // Compute exact travelCost delta on edges touching [minPos..maxPos].
    const int edgeEnd = std::min(n, maxPos + 1);
    int64_t oldSegCost = 0;
    int64_t newSegCost = 0;
    for (int k = minPos; k <= edgeEnd; k++) {
        const int oldU = curr.tour[k - 1];
        const int oldV = curr.tour[k];
        const int newU = (k - 1 < minPos) ? curr.tour[k - 1] : workTour[k - 1];
        const int newV = (k > maxPos) ? curr.tour[k] : workTour[k];
        oldSegCost += inst.travel(oldU, oldV);
        newSegCost += inst.travel(newU, newV);
    }

    // Compute exact new penalty from minPos onward with early exit past maxPos.
    int64_t totalPen = prefixPen[minPos - 1];
    int64_t currFinish = curr.finishTime[minPos - 1];
    int prevNode = curr.tour[minPos - 1];

    for (int k = minPos; k <= n; k++) {
        const int v = (k <= maxPos) ? workTour[k] : curr.tour[k];
        const int64_t arr = currFinish + inst.travel(prevNode, v);
        const int64_t st = std::max<int64_t>(arr, static_cast<int64_t>(inst.earliest[v]));
        currFinish = st + inst.service[v];
        if (currFinish > inst.latest[v]) {
            totalPen += (currFinish - inst.latest[v]);
        }
        prevNode = v;

        if (k > maxPos && currFinish == curr.finishTime[k]) {
            // Remaining suffix is identical to curr.
            totalPen += (prefixPen[n] - prefixPen[k]);
            break;
        }
    }

    return MoveEval{curr.travelCost - oldSegCost + newSegCost, totalPen};
}

void commitMove(const Instance &inst,
                RouteSolution &curr,
                std::vector<int> &posOfNode,
                std::vector<int64_t> &prefixPen,
                const SAMove &mv,
                const MoveEval &ev) noexcept {
    const int n = inst.n;
    const int minPos = moveMinPos(mv);
    const int maxPos = moveMaxAffectedPos(mv);

    applyMoveToTour(curr.tour, mv);
    for (int k = minPos; k <= maxPos; k++) {
        posOfNode[curr.tour[k]] = k;
    }

    int64_t currFinish = curr.finishTime[minPos - 1];
    int64_t penAcc = prefixPen[minPos - 1];
    for (int k = minPos; k <= n; k++) {
        const int u = curr.tour[k - 1];
        const int v = curr.tour[k];
        const int64_t arr = currFinish + inst.travel(u, v);
        const int64_t st = std::max<int64_t>(arr, static_cast<int64_t>(inst.earliest[v]));
        currFinish = st + inst.service[v];
        const int64_t tard = std::max<int64_t>(0, currFinish - inst.latest[v]);
        penAcc += tard;

        if (k > maxPos && currFinish == curr.finishTime[k]) {
            // Shift remaining prefixPen by constant delta.
            const int64_t deltaPen = penAcc - prefixPen[k];
            if (deltaPen != 0) {
                for (int r = k; r <= n; r++) {
                    prefixPen[r] += deltaPen;
                }
            }
            break;
        }
        curr.finishTime[k] = currFinish;
        prefixPen[k] = penAcc;
    }

    curr.travelCost = ev.travelCost;
    curr.penalty = ev.penalty;
    curr.completionTime = curr.finishTime[n];
    curr.feasible = (ev.penalty == 0);
}

SAMove sampleMove(const Instance &inst,
                  const RouteSolution &curr,
                  const std::vector<int> &posOfNode,
                  std::mt19937 &rng) {
    const int n = inst.n;
    SAMove mv;

    std::uniform_int_distribution<int> typeDist(0, 99);
    const int r = typeDist(rng);
    if (r < 45) {
        mv.type = MoveType::Relocate;
    } else if (r < 65) {
        mv.type = MoveType::Swap;
    } else if (r < 85) {
        mv.type = MoveType::TwoOpt;
    } else if (n >= 3) {
        mv.type = MoveType::OrOpt2;
    } else {
        mv.type = MoveType::Relocate;
    }

    std::uniform_int_distribution<int> posDist(1, n);

    if (mv.type == MoveType::Relocate) {
        mv.a = posDist(rng);
        const int u = curr.tour[mv.a];
        if (n > 80 && !inst.candidates[u].empty() && (typeDist(rng) < 70)) {
            std::uniform_int_distribution<int> cDist(0, static_cast<int>(inst.candidates[u].size()) - 1);
            const int neighbor = inst.candidates[u][cDist(rng)];
            int target = posOfNode[neighbor];
            if (typeDist(rng) < 50 && target < n) target++;
            mv.b = std::clamp(target, 1, n);
        } else {
            mv.b = posDist(rng);
        }
        if (mv.a == mv.b) {
            mv.b = (mv.a < n) ? (mv.a + 1) : (mv.a - 1);
        }
    } else if (mv.type == MoveType::Swap) {
        mv.a = posDist(rng);
        const int u = curr.tour[mv.a];
        if (n > 80 && !inst.candidates[u].empty() && (typeDist(rng) < 65)) {
            std::uniform_int_distribution<int> cDist(0, static_cast<int>(inst.candidates[u].size()) - 1);
            mv.b = posOfNode[inst.candidates[u][cDist(rng)]];
        } else {
            mv.b = posDist(rng);
        }
        if (mv.a == mv.b) {
            mv.b = (mv.a < n) ? (mv.a + 1) : (mv.a - 1);
        }
        if (mv.a > mv.b) std::swap(mv.a, mv.b);
    } else if (mv.type == MoveType::TwoOpt) {
        mv.a = posDist(rng);
        const int maxSpan = (n > 80) ? std::min(n - 1, 35) : (n - 1);
        std::uniform_int_distribution<int> spanDist(1, std::max(1, maxSpan));
        const int span = spanDist(rng);
        if (mv.a + span <= n) {
            mv.b = mv.a + span;
        } else if (mv.a - span >= 1) {
            mv.b = mv.a;
            mv.a = mv.b - span;
        } else {
            mv.a = 1;
            mv.b = n;
        }
    } else {
        // OrOpt2: block [a, a+1] where a in [1..n-1], destination start b in [1..n-1], b != a.
        std::uniform_int_distribution<int> blkDist(1, n - 1);
        mv.a = blkDist(rng);
        const int u = curr.tour[mv.a];
        if (n > 80 && !inst.candidates[u].empty() && (typeDist(rng) < 65)) {
            std::uniform_int_distribution<int> cDist(0, static_cast<int>(inst.candidates[u].size()) - 1);
            mv.b = std::clamp(posOfNode[inst.candidates[u][cDist(rng)]], 1, n - 1);
        } else {
            mv.b = blkDist(rng);
        }
        if (mv.a == mv.b) {
            mv.b = (mv.a < n - 1) ? (mv.a + 1) : (mv.a - 1);
        }
    }

    return mv;
}

} // namespace

RouteSolution solveSA(const Instance &inst, const SAConfig &cfg, SAStats *outStats) {
    WallTimer timer;
    SAStats stats;
    const int n = inst.n;

    if (n <= 1) {
        RouteSolution trivial(n);
        evaluateFullRoute(inst, trivial, true);
        stats.feasibleFound = trivial.feasible;
        stats.bestCost = trivial.travelCost;
        stats.bestPenalty = trivial.penalty;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return trivial;
    }

    const double initBudget = std::clamp(0.10 * cfg.timeLimitSec, 0.02, 0.25);
    RouteSolution curr = buildInitialSolution(inst, cfg.seed, initBudget);
    evaluateFullRoute(inst, curr, true);

    RouteSolution bestFeasible;
    bool hasFeasible = false;
    RouteSolution bestOverall = curr;

    if (curr.feasible) {
        bestFeasible = curr;
        hasFeasible = true;
        stats.timeToBestSec = timer.elapsedSeconds();
    }

    std::ofstream logOut;
    if (!cfg.logFilePath.empty()) {
        logOut.open(cfg.logFilePath);
        if (logOut.is_open()) {
            logOut << "time_sec,iter,best_cost,current_cost,penalty,temp,lambda\n";
            if (hasFeasible) {
                logOut << std::fixed << std::setprecision(6) << stats.timeToBestSec
                       << ",0," << bestFeasible.travelCost << "," << curr.travelCost
                       << "," << curr.penalty << ",0.0," << cfg.initialLambda << "\n";
            }
        }
    }

    std::vector<int> posOfNode;
    std::vector<int64_t> prefixPen;
    std::vector<int> workTour(n + 1, 0);
    buildPosOfNode(curr, posOfNode);
    buildPrefixPenalty(inst, curr, prefixPen);

    std::mt19937 rng(cfg.seed ^ 0x9E3779B9U);
    std::uniform_real_distribution<double> u01(0.0, 1.0);

    const double baseTemp = std::max(1.0, cfg.initTempFactor * inst.avgTravelCost);
    double cycleStartTemp = baseTemp;
    double temp = baseTemp;
    double lambda = std::clamp(cfg.initialLambda, cfg.minLambda, cfg.maxLambda);

    int feasibleInWindow = 0;
    int windowCount = 0;
    int stagnantCount = 0;
    double lastReheatTime = timer.elapsedSeconds();

    while (true) {
        if ((stats.iterations & 255ULL) == 0ULL) {
            const double elapsed = timer.elapsedSeconds();
            if (elapsed >= cfg.timeLimitSec) break;

            // Smooth exponential cooling tied to remaining time in the current heating cycle.
            const double cycleDuration = std::max(0.05, cfg.timeLimitSec - lastReheatTime);
            const double progress = std::clamp((elapsed - lastReheatTime) / cycleDuration, 0.0, 1.0);
            if (cycleStartTemp > cfg.minTemp) {
                temp = cycleStartTemp * std::pow(cfg.minTemp / cycleStartTemp, progress);
            } else {
                temp = cfg.minTemp;
            }
            if (temp < cfg.minTemp) temp = cfg.minTemp;
        }

        const SAMove mv = sampleMove(inst, curr, posOfNode, rng);
        const MoveEval ev = evaluateCandidateMove(inst, curr, prefixPen, workTour, mv);

        const double currScore = static_cast<double>(curr.travelCost) + lambda * static_cast<double>(curr.penalty);
        const double candScore = static_cast<double>(ev.travelCost) + lambda * static_cast<double>(ev.penalty);
        const double delta = candScore - currScore;

        bool accept = false;
        if (delta <= 0.0) {
            accept = true;
        } else if (temp > cfg.minTemp) {
            const double prob = std::exp(-delta / temp);
            if (u01(rng) < prob) {
                accept = true;
            }
        }

        stats.iterations++;
        stagnantCount++;

        if (accept) {
            commitMove(inst, curr, posOfNode, prefixPen, mv, ev);
            stats.acceptedMoves++;

            if (curr.feasible) {
                if (!hasFeasible || curr.travelCost < bestFeasible.travelCost) {
                    bestFeasible = curr;
                    hasFeasible = true;
                    stagnantCount = 0;
                    stats.timeToBestSec = timer.elapsedSeconds();
                    if (logOut.is_open()) {
                        logOut << std::fixed << std::setprecision(6) << stats.timeToBestSec
                               << "," << stats.iterations
                               << "," << bestFeasible.travelCost
                               << "," << curr.travelCost
                               << "," << curr.penalty
                               << "," << temp
                               << "," << lambda << "\n";
                    }
                }
            } else if (!hasFeasible) {
                if (curr.penalty < bestOverall.penalty ||
                    (curr.penalty == bestOverall.penalty && curr.travelCost < bestOverall.travelCost)) {
                    bestOverall = curr;
                    stagnantCount = 0;
                }
            }
        }

        windowCount++;
        if (curr.feasible) feasibleInWindow++;

        if (windowCount >= cfg.adaptInterval) {
            const double feasRate = static_cast<double>(feasibleInWindow) / static_cast<double>(windowCount);
            if (feasRate > 0.75) {
                lambda = std::max(cfg.minLambda, lambda * 0.90);
            } else if (feasRate < 0.25) {
                lambda = std::min(cfg.maxLambda, lambda * 1.25);
            }
            windowCount = 0;
            feasibleInWindow = 0;
        }

        if (stagnantCount >= cfg.stagnationIters) {
            stagnantCount = 0;
            stats.reheats++;
            lastReheatTime = timer.elapsedSeconds();
            cycleStartTemp = std::max(cfg.minTemp, baseTemp * 0.6);
            temp = cycleStartTemp;

            // Restart from best known tour and apply a few random relocate kicks.
            curr = hasFeasible ? bestFeasible : bestOverall;
            const int kicks = std::clamp(n / 20, 2, 10);
            std::uniform_int_distribution<int> pDist(1, n);
            for (int k = 0; k < kicks; k++) {
                int a = pDist(rng);
                int b = pDist(rng);
                if (a != b) {
                    applyMoveToTour(curr.tour, SAMove{MoveType::Relocate, a, b});
                }
            }
            evaluateFullRoute(inst, curr, false);
            buildPosOfNode(curr, posOfNode);
            buildPrefixPenalty(inst, curr, prefixPen);
        }
    }

    RouteSolution finalSol = hasFeasible ? bestFeasible : bestOverall;
    evaluateFullRoute(inst, finalSol, true);

    stats.feasibleFound = finalSol.feasible;
    stats.bestCost = finalSol.travelCost;
    stats.bestPenalty = finalSol.penalty;
    stats.elapsedSec = timer.elapsedSeconds();
    if (outStats) *outStats = stats;

    return finalSol;
}

} // namespace metaheuristics
