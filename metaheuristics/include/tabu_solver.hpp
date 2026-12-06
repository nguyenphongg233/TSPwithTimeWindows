#ifndef METAHEURISTICS_TABU_SOLVER_HPP
#define METAHEURISTICS_TABU_SOLVER_HPP

#include "model.hpp"
#include <cstdint>
#include <string>

namespace metaheuristics {

/**
 * Configuration for the Adaptive-Penalty Tabu Search (TS) solver:
 * - Evaluates best-admissible `Relocate`, `Swap`, and short-span `2-Opt` neighborhoods
 *   accelerated by candidate lists and early-exit suffix evaluation.
 * - Uses dynamic randomized tabu tenures, aspiration criterion, adaptive time-window
 *   penalties, and stagnation diversification perturbations.
 */
struct TabuConfig {
    double timeLimitSec  = 10.0;
    uint32_t seed        = 42;
    int minTenure        = 0; // 0 = auto-scale with sqrt(N)
    int maxTenure        = 0; // 0 = auto-scale with sqrt(N)
    double initialLambda = 25.0;
    double minLambda     = 2.0;
    double maxLambda     = 5000.0;
    int adaptInterval    = 25;
    int stagnationIters  = 150;
    std::string logFilePath;
};

/**
 * Runtime diagnostics reported by `solveTabu`.
 */
struct TabuStats {
    uint64_t iterations     = 0;
    int diversifications    = 0;
    uint64_t aspirationHits = 0;
    bool feasibleFound      = false;
    int64_t bestCost        = 0;
    int64_t bestPenalty     = 0;
    double timeToBestSec    = 0.0;
    double elapsedSec       = 0.0;
};

RouteSolution solveTabu(const Instance &inst,
                        const TabuConfig &cfg = TabuConfig{},
                        TabuStats *outStats = nullptr);

} // namespace metaheuristics

#endif
