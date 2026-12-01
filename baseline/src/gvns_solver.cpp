#include "gvns_solver.hpp"
#include "local_search.hpp"
#include "phase1_feasibility.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <random>
#include <utility>
#include <vector>

namespace baseline {

namespace {

void shakeFeasibleSolution(const Instance &inst,
                           RouteSolution &sol,
                           int level,
                           std::mt19937 &rng,
                           std::vector<int> &candidateTargets) noexcept {
    const int n = inst.n;
    if (n <= 1) return;

    const int numPerturbations = level * 2;
    std::uniform_int_distribution<int> posDist(1, n);

    for (int step = 0; step < numPerturbations; step++) {
        candidateTargets.clear();
        const int fromPos = posDist(rng);
        const int movedNode = sol.tour[fromPos];

        for (int toPos = fromPos - 1; toPos >= 1; toPos--) {
            if (!inst.isCompatible(movedNode, sol.tour[toPos])) {
                break;
            }
            candidateTargets.push_back(toPos);
        }

        for (int toPos = fromPos + 1; toPos <= n; toPos++) {
            if (!inst.isCompatible(sol.tour[toPos], movedNode)) {
                break;
            }
            candidateTargets.push_back(toPos);
        }

        int poolSize = static_cast<int>(candidateTargets.size());
        while (poolSize > 0) {
            const int pick = static_cast<int>(rng() % static_cast<uint32_t>(poolSize));
            const int toPos = candidateTargets[pick];
            if (Local1Shift::isShiftFeasible(inst, sol, fromPos, toPos)) {
                const int uPrev = sol.tour[fromPos - 1];
                const int64_t savingRemove = (fromPos < n)
                    ? (static_cast<int64_t>(inst.travel(uPrev, movedNode))
                       + inst.travel(movedNode, sol.tour[fromPos + 1])
                       - inst.travel(uPrev, sol.tour[fromPos + 1]))
                    : static_cast<int64_t>(inst.travel(uPrev, movedNode));

                int64_t addedInsert = 0;
                if (toPos < fromPos) {
                    const int vPrev = sol.tour[toPos - 1];
                    const int v = sol.tour[toPos];
                    addedInsert = static_cast<int64_t>(inst.travel(vPrev, movedNode))
                                + inst.travel(movedNode, v)
                                - inst.travel(vPrev, v);
                } else {
                    const int v = sol.tour[toPos];
                    addedInsert = (toPos < n)
                        ? (static_cast<int64_t>(inst.travel(v, movedNode))
                           + inst.travel(movedNode, sol.tour[toPos + 1])
                           - inst.travel(v, sol.tour[toPos + 1]))
                        : static_cast<int64_t>(inst.travel(v, movedNode));
                }

                Local1Shift::applyFeasibleShift(inst, sol, fromPos, toPos, addedInsert - savingRemove);
                break;
            }
            poolSize--;
            std::swap(candidateTargets[pick], candidateTargets[poolSize]);
        }
    }
}

void runPhase2VNS(const Instance &inst,
                  RouteSolution &sol,
                  LocalVND &vnd,
                  const GVNSConfig &cfg,
                  std::mt19937 &rng,
                  const WallTimer &timer,
                  std::vector<int> &scratchTargets) {
    vnd.improve(sol, rng, timer, cfg.timeLimitSec);

    int level = 1;
    int iterAtLevel = 0;

    while (level < cfg.levelMax && timer.elapsedSeconds() < cfg.timeLimitSec) {
        RouteSolution candidate = sol;
        shakeFeasibleSolution(inst, candidate, level, rng, scratchTargets);
        vnd.improve(candidate, rng, timer, cfg.timeLimitSec);

        if (candidate.travelCost < sol.travelCost) {
            sol = std::move(candidate);
            level = 1;
            iterAtLevel = 0;
        } else {
            if (iterAtLevel > cfg.iterPerLevel) {
                level++;
                iterAtLevel = 0;
            }
        }
        iterAtLevel++;
    }
}

}

RouteSolution solveGVNS(const Instance &inst,
                        const GVNSConfig &cfg,
                        const std::string &logFilePath) {
    WallTimer timer;
    std::mt19937 rng(cfg.seed);

    std::ofstream logOut;
    if (!logFilePath.empty()) {
        logOut.open(logFilePath);
        if (logOut.is_open()) {
            logOut << "#start,feasible,travel_cost,penalty,elapsed_sec\n";
        }
    }

    if (inst.n == 0) {
        RouteSolution emptySol(0);
        emptySol.feasible = true;
        return emptySol;
    }

    Phase1Feasibility phase1(inst);
    LocalVND vnd(inst);
    std::vector<int> scratchTargets;
    scratchTargets.reserve(inst.n);

    RouteSolution bestSol(inst.n);
    bool hasBest = false;

    int startIdx = 0;
    while (timer.elapsedSeconds() < cfg.timeLimitSec) {
        if (!cfg.runUntilTimeLimit && startIdx >= cfg.maxStarts) {
            break;
        }
        startIdx++;

        RouteSolution cand = phase1.construct(rng, timer, cfg.timeLimitSec);
        if (cand.feasible && timer.elapsedSeconds() < cfg.timeLimitSec) {
            runPhase2VNS(inst, cand, vnd, cfg, rng, timer, scratchTargets);
        }

        evaluateFullRoute(inst, cand, true);

        bool updatedBest = false;
        if (!hasBest) {
            bestSol = cand;
            hasBest = true;
            updatedBest = true;
        } else if (cand.feasible && !bestSol.feasible) {
            bestSol = cand;
            updatedBest = true;
        } else if (cand.feasible && bestSol.feasible && cand.travelCost < bestSol.travelCost) {
            bestSol = cand;
            updatedBest = true;
        } else if (!cand.feasible && !bestSol.feasible && cand.penalty < bestSol.penalty) {
            bestSol = cand;
            updatedBest = true;
        }

        if (updatedBest && logOut.is_open()) {
            logOut << startIdx << ","
                   << (bestSol.feasible ? 1 : 0) << ","
                   << bestSol.travelCost << ","
                   << bestSol.penalty << ","
                   << std::fixed << std::setprecision(6) << timer.elapsedSeconds() << "\n";
        }
    }

    if (!hasBest) {
        evaluateFullRoute(inst, bestSol, true);
    }
    return bestSol;
}

}
