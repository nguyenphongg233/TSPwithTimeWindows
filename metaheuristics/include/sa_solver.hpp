#ifndef METAHEURISTICS_SA_SOLVER_HPP
#define METAHEURISTICS_SA_SOLVER_HPP

#include "model.hpp"
#include <cstdint>
#include <string>

namespace metaheuristics {

/**
 * Configuration for the Adaptive-Penalty Simulated Annealing (SA) solver:
 * - Explores 4 neighborhoods (`Relocate`, `Swap`, `2-Opt`, `Or-Opt-2`) using candidate-list
 *   guidance on large instances and early-exit suffix evaluation.
 * - Uses an adaptive penalty objective `travelCost + lambda * penalty` with periodic
 *   temperature reheating upon stagnation.
 */
struct SAConfig {
    double timeLimitSec   = 10.0;
    uint32_t seed         = 42;
    double initTempFactor = 0.35;
    double minTemp        = 1e-3;
    double initialLambda  = 25.0;
    double minLambda      = 2.0;
    double maxLambda      = 5000.0;
    int adaptInterval     = 100;
    int stagnationIters   = 40000;
    std::string logFilePath;
};

/**
 * Runtime diagnostics reported by `solveSA`.
 */
struct SAStats {
    uint64_t iterations    = 0;
    uint64_t acceptedMoves = 0;
    int reheats            = 0;
    bool feasibleFound     = false;
    int64_t bestCost       = 0;
    int64_t bestPenalty    = 0;
    double timeToBestSec   = 0.0;
    double elapsedSec      = 0.0;
};

RouteSolution solveSA(const Instance &inst,
                      const SAConfig &cfg = SAConfig{},
                      SAStats *outStats = nullptr);

} // namespace metaheuristics

#endif
