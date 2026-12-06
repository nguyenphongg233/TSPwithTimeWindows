#include "tabu_solver.hpp"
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

enum class TabuMoveType : int {
    Relocate = 0,
    Swap = 1,
    TwoOpt = 2
};

struct TabuMove {
    TabuMoveType type = TabuMoveType::Relocate;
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

void applyMoveToTour(std::vector<int> &tour, const TabuMove &mv) noexcept {
    if (mv.type == TabuMoveType::Relocate) {
        const int node = tour[mv.a];
        if (mv.a < mv.b) {
            for (int k = mv.a; k < mv.b; k++) tour[k] = tour[k + 1];
            tour[mv.b] = node;
        } else {
            for (int k = mv.a; k > mv.b; k--) tour[k] = tour[k - 1];
            tour[mv.b] = node;
        }
    } else if (mv.type == TabuMoveType::Swap) {
        std::swap(tour[mv.a], tour[mv.b]);
    } else {
        std::reverse(tour.begin() + mv.a, tour.begin() + mv.b + 1);
    }
}

MoveEval evaluateCandidateMove(const Instance &inst,
                               const RouteSolution &curr,
                               const std::vector<int64_t> &prefixPen,
                               std::vector<int> &workTour,
                               const TabuMove &mv) noexcept {
    const int n = inst.n;
    const int minPos = std::min(mv.a, mv.b);
    const int maxPos = std::max(mv.a, mv.b);

    for (int k = minPos; k <= maxPos; k++) {
        workTour[k] = curr.tour[k];
    }
    applyMoveToTour(workTour, mv);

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
                const TabuMove &mv,
                const MoveEval &ev) noexcept {
    const int n = inst.n;
    const int minPos = std::min(mv.a, mv.b);
    const int maxPos = std::max(mv.a, mv.b);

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

} // namespace

RouteSolution solveTabu(const Instance &inst, const TabuConfig &cfg, TabuStats *outStats) {
    WallTimer timer;
    TabuStats stats;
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
            logOut << "time_sec,iter,best_cost,current_cost,penalty,lambda\n";
            if (hasFeasible) {
                logOut << std::fixed << std::setprecision(6) << stats.timeToBestSec
                       << ",0," << bestFeasible.travelCost << "," << curr.travelCost
                       << "," << curr.penalty << "," << cfg.initialLambda << "\n";
            }
        }
    }

    const int autoMin = std::max(5, static_cast<int>(std::sqrt(static_cast<double>(n))) + 2);
    const int autoMax = std::max(autoMin + 4, autoMin * 2);
    const int minTenure = (cfg.minTenure > 0) ? cfg.minTenure : autoMin;
    const int maxTenure = (cfg.maxTenure >= minTenure) ? cfg.maxTenure : autoMax;

    std::vector<int> posOfNode;
    std::vector<int64_t> prefixPen;
    std::vector<int> workTour(n + 1, 0);
    buildPosOfNode(curr, posOfNode);
    buildPrefixPenalty(inst, curr, prefixPen);

    // Tabu expiration table: tabuUntil[node * (n + 1) + pos] > iter means moving `node` to `pos` is tabu.
    const size_t tableSize = static_cast<size_t>(n + 1) * (n + 1);
    std::vector<uint64_t> tabuUntil(tableSize, 0);
    auto isTabuPos = [&](int node, int pos, uint64_t iter) noexcept -> bool {
        return tabuUntil[static_cast<size_t>(node) * (n + 1) + pos] > iter;
    };
    auto setTabuPos = [&](int node, int pos, uint64_t expireIter) noexcept {
        tabuUntil[static_cast<size_t>(node) * (n + 1) + pos] = expireIter;
    };

    std::mt19937 rng(cfg.seed ^ 0xA5A5A5A5U);
    std::uniform_int_distribution<int> tenureDist(minTenure, maxTenure);

    double lambda = std::clamp(cfg.initialLambda, cfg.minLambda, cfg.maxLambda);
    int feasibleInWindow = 0;
    int windowCount = 0;
    int stagnantCount = 0;

    std::vector<int> targetBuf;
    targetBuf.reserve(96);

    while (!timer.isTimeUp(cfg.timeLimitSec)) {
        const uint64_t iter = stats.iterations + 1;

        bool foundMove = false;
        bool bestWasAspiration = false;
        TabuMove bestMove;
        MoveEval bestEval;
        double bestScore = std::numeric_limits<double>::infinity();

        auto considerMove = [&](const TabuMove &mv, bool moveTabu) {
            const MoveEval ev = evaluateCandidateMove(inst, curr, prefixPen, workTour, mv);
            const bool aspiration =
                (ev.penalty == 0 && (!hasFeasible || ev.travelCost < bestFeasible.travelCost)) ||
                (!hasFeasible && ev.penalty < bestOverall.penalty);

            if (moveTabu && !aspiration) return;

            const double score = static_cast<double>(ev.travelCost) + lambda * static_cast<double>(ev.penalty);
            if (!foundMove || score < bestScore) {
                foundMove = true;
                bestMove = mv;
                bestEval = ev;
                bestScore = score;
                bestWasAspiration = (moveTabu && aspiration);
            }
        };

        // 1. Relocate neighborhood (full for N <= 100, candidate-guided for N > 100).
        for (int a = 1; a <= n; a++) {
            if ((a & 31) == 0 && timer.isTimeUp(cfg.timeLimitSec)) break;
            const int u = curr.tour[a];

            if (n <= 100) {
                for (int b = 1; b <= n; b++) {
                    if (a == b) continue;
                    const bool tabu = isTabuPos(u, b, iter);
                    considerMove(TabuMove{TabuMoveType::Relocate, a, b}, tabu);
                }
            } else {
                targetBuf.clear();
                for (int d = -2; d <= 2; d++) {
                    int pos = a + d;
                    if (pos >= 1 && pos <= n && pos != a) targetBuf.push_back(pos);
                }
                const int maxCand = std::min(24, static_cast<int>(inst.candidates[u].size()));
                for (int ci = 0; ci < maxCand; ci++) {
                    int nbPos = posOfNode[inst.candidates[u][ci]];
                    if (nbPos != a) targetBuf.push_back(nbPos);
                    if (nbPos + 1 <= n && nbPos + 1 != a) targetBuf.push_back(nbPos + 1);
                }
                std::sort(targetBuf.begin(), targetBuf.end());
                targetBuf.erase(std::unique(targetBuf.begin(), targetBuf.end()), targetBuf.end());

                for (int b : targetBuf) {
                    const bool tabu = isTabuPos(u, b, iter);
                    considerMove(TabuMove{TabuMoveType::Relocate, a, b}, tabu);
                }
            }
        }

        // 2. Swap neighborhood (full for N <= 60, candidate-guided for N > 60).
        if (!timer.isTimeUp(cfg.timeLimitSec)) {
            if (n <= 60) {
                for (int a = 1; a < n; a++) {
                    const int u = curr.tour[a];
                    for (int b = a + 1; b <= n; b++) {
                        const int v = curr.tour[b];
                        const bool tabu = isTabuPos(u, b, iter) && isTabuPos(v, a, iter);
                        considerMove(TabuMove{TabuMoveType::Swap, a, b}, tabu);
                    }
                }
            } else {
                for (int a = 1; a <= n; a++) {
                    if ((a & 31) == 0 && timer.isTimeUp(cfg.timeLimitSec)) break;
                    const int u = curr.tour[a];
                    const int maxCand = std::min(16, static_cast<int>(inst.candidates[u].size()));
                    for (int ci = 0; ci < maxCand; ci++) {
                        int b = posOfNode[inst.candidates[u][ci]];
                        if (b <= a) continue;
                        const int v = curr.tour[b];
                        const bool tabu = isTabuPos(u, b, iter) && isTabuPos(v, a, iter);
                        considerMove(TabuMove{TabuMoveType::Swap, a, b}, tabu);
                    }
                }
            }
        }

        // 3. Short-span 2-Opt neighborhood.
        if (!timer.isTimeUp(cfg.timeLimitSec)) {
            const int maxSpan = (n <= 100) ? std::min(n - 1, 15) : 12;
            for (int l = 1; l < n; l++) {
                if ((l & 31) == 0 && timer.isTimeUp(cfg.timeLimitSec)) break;
                const int rMax = std::min(n, l + maxSpan);
                const int u = curr.tour[l];
                for (int r = l + 2; r <= rMax; r++) {
                    const int v = curr.tour[r];
                    const bool tabu = isTabuPos(u, r, iter) && isTabuPos(v, l, iter);
                    considerMove(TabuMove{TabuMoveType::TwoOpt, l, r}, tabu);
                }
            }
        }

        if (!foundMove) break;

        // Record tabu tenure for displaced nodes BEFORE mutating curr.tour.
        const uint64_t expire = iter + static_cast<uint64_t>(tenureDist(rng));
        if (bestMove.type == TabuMoveType::Relocate) {
            setTabuPos(curr.tour[bestMove.a], bestMove.a, expire);
        } else {
            setTabuPos(curr.tour[bestMove.a], bestMove.a, expire);
            setTabuPos(curr.tour[bestMove.b], bestMove.b, expire);
        }

        commitMove(inst, curr, posOfNode, prefixPen, bestMove, bestEval);
        stats.iterations = iter;
        if (bestWasAspiration) stats.aspirationHits++;
        stagnantCount++;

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

        windowCount++;
        if (curr.feasible) feasibleInWindow++;

        if (windowCount >= cfg.adaptInterval) {
            const double feasRate = static_cast<double>(feasibleInWindow) / static_cast<double>(windowCount);
            if (feasRate > 0.75) {
                lambda = std::max(cfg.minLambda, lambda * 0.85);
            } else if (feasRate < 0.25) {
                lambda = std::min(cfg.maxLambda, lambda * 1.30);
            }
            windowCount = 0;
            feasibleInWindow = 0;
        }

        if (stagnantCount >= cfg.stagnationIters) {
            stagnantCount = 0;
            stats.diversifications++;

            curr = hasFeasible ? bestFeasible : bestOverall;
            const int kicks = std::clamp(n / 15, 3, 14);
            std::uniform_int_distribution<int> pDist(1, n);
            for (int k = 0; k < kicks; k++) {
                int a = pDist(rng);
                int b = pDist(rng);
                if (a != b) {
                    applyMoveToTour(curr.tour, TabuMove{TabuMoveType::Relocate, a, b});
                }
            }
            evaluateFullRoute(inst, curr, false);
            buildPosOfNode(curr, posOfNode);
            buildPrefixPenalty(inst, curr, prefixPen);
            std::fill(tabuUntil.begin(), tabuUntil.end(), 0ULL);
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
