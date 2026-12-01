#ifndef BASELINE_GVNS_SOLVER_HPP
#define BASELINE_GVNS_SOLVER_HPP

#include "gvns_model.hpp"
#include <cstdint>
#include <string>

namespace baseline {

/**
 * Hyperparameters for the Multi-Start GVNS baseline (da Silva & Urrutia, 2010):
 * - `levelMax`          : Maximum VNS perturbation level in Phase 2 (paper default = 8).
 * - `iterPerLevel`      : Non-improving iterations per level before incrementing (default = 30).
 * - `maxStarts`         : Maximum outer restarts when `runUntilTimeLimit == false` (default = 30).
 * - `timeLimitSec`      : Wall-clock time budget per instance in seconds.
 * - `runUntilTimeLimit` : Continues outer restarts until `timeLimitSec` expires.
 */
struct GVNSConfig {
    int levelMax = 8;
    int iterPerLevel = 30;
    int maxStarts = 30;
    double timeLimitSec = 3.0;
    bool runUntilTimeLimit = true;
    uint32_t seed = 42;
};

RouteSolution solveGVNS(const Instance &inst,
                        const GVNSConfig &cfg = GVNSConfig{},
                        const std::string &logFilePath = "");

}

#endif
