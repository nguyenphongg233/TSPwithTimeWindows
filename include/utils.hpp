#ifndef UTILS_HPP
#define UTILS_HPP

#include "problem.hpp"
#include "solution.hpp"
#include <chrono>
#include <cstdint>
#include <string>

/**
 * Configuration parameters for synthetic benchmark generation (guaranteed feasible):
 * - Samples 2D coordinates, constructs a semi-greedy reference tour (`plantedRoute`),
 *   and generates feasible time windows `[e_i, l_i]` controlled by `windowSlack` and `waitChancePct`.
 */
struct TestGenConfig {
    uint32_t seed     = 23;
    int maxCoord      = 1000;
    int minService    = 5;
    int maxService    = 30;
    int nearestK      = 5;
    int windowSlack   = 300;
    int waitChancePct = 20;
    int maxWaitTime   = 20;
};

/**
 * Hyperparameters and ablation flags for the ALNS + VND solver:
 * - Default portfolio activates the ablation-selected 7-operator configuration:
 *   4 Destroy (`Random`, `Segment`, `Related`, `EliteEdge`) and 3 Repair
 *   (`Greedy`, `Two-Regret`, `Three-Regret`), while keeping `Worst` and `Waiting`
 *   optional via flags.
 */
struct SolverConfig {
    uint32_t seed                = 42;
    double timeLimitSec          = 20.0;
    int candidateListSize        = 20;
    double initialTemp           = 1000.0;
    double coolingRate           = 0.9995;
    double minDestroyRatio       = 0.02;
    double maxDestroyRatio       = 0.15;
    int elitePoolSize            = 20;
    double eliteRestartProb      = 0.30;
    bool useLocalSearch          = true;
    bool useAdaptiveWeights      = true;
    bool enableRandomRemoval     = true;
    bool enableWorstRemoval      = false;
    bool enableSegmentRemoval    = true;
    bool enableRelatedRemoval    = true;
    bool enableEliteEdgeRemoval  = true;
    bool enableWaitingRemoval    = false;
    bool enableGreedyInsertion   = true;
    bool enableTwoRegret         = true;
    bool enableThreeRegret       = true;
    bool useElitePool            = true;
};

/**
 * Monotonic wall-clock timer backed by `std::chrono::steady_clock`.
 */
struct Timer {
    std::chrono::steady_clock::time_point startTime;

    Timer() : startTime(std::chrono::steady_clock::now()) {}
    void reset() noexcept {
        startTime = std::chrono::steady_clock::now();
    }

    double elapsedSeconds() const noexcept {
        std::chrono::duration<double> diff = std::chrono::steady_clock::now() - startTime;
        return diff.count();
    }

    bool isTimeUp(double limitSeconds) const noexcept {
        return elapsedSeconds() >= limitSeconds;
    }
};

Problem generateTestCase(int n,
                         const TestGenConfig &cfg = TestGenConfig{},
                         Solution *outPlantedSol = nullptr);

bool saveProblemToFile(const Problem &problem, const std::string &filename);
bool generateDataset(const std::string &outputDir = "data/input");

#endif
