#ifndef EXACT_SEARCH_HPP
#define EXACT_SEARCH_HPP

#include "problem.hpp"
#include "solution.hpp"
#include <cstdint>

/**
 * Configuration for Group 1 (Exact: Branch & Bound, Dominance DP) and
 * Group 2 (Bridge: A* Search, Beam Search) solvers under `open_travel_v2`.
 */
struct ExactSearchConfig {
    double timeLimitSec   = 10.0;
    uint32_t seed         = 42;
    bool useWarmStart     = true;    // Warm-start BnB / DP upper bound via fast heuristic
    int maxDpN            = 22;      // Safety cap for bitmask Dominance DP (2^N states)
    int maxAStarN         = 60;      // Bitmask cap for A* Search (uint64_t mask)
    size_t maxAStarNodes  = 2000000; // Memory cap for A* expanded/pushed states
    int beamWidth         = 64;      // Beam width W for Beam Search
    int beamBranchLimit   = 32;      // Max candidate expansions per beam state when N is large
};

/**
 * Runtime diagnostics reported by exact and bridge search solvers.
 */
struct ExactSearchStats {
    bool optimal          = false;   // True iff optimality (or infeasibility) was proven
    bool timedOut         = false;   // True iff search stopped due to timeLimitSec or cap
    uint64_t nodesVisited = 0;       // States / search-tree nodes expanded
    uint64_t nodesPruned  = 0;       // States pruned by feasibility, lower bound, or dominance
    double elapsedSec     = 0.0;
};

/**
 * Group 1.1: Exact Branch and Bound (DFS) for Open-TSPTW.
 * - Uses immediate lookahead feasibility pruning on all unvisited customers,
 *   admissible open-path min-in / min-out lower bounds, and deadline-ordered branching.
 * - Best suited for small instances (N <= 25, or up to ~40 with tight time windows).
 */
Solution solveBranchAndBound(const Problem &problem,
                             const ExactSearchConfig &cfg = ExactSearchConfig{},
                             ExactSearchStats *outStats = nullptr);

/**
 * Group 1.2: Exact Dominance Bitmask Dynamic Programming (Held-Karp / Dumas et al., 1995).
 * - Maintains Pareto-undominated `(finishTime, travelCost)` label lists per `(mask, u)`
 *   layer-by-layer, with lookahead feasibility and lower-bound pruning.
 * - Exact for N <= cfg.maxDpN (default 22).
 */
Solution solveDominanceDP(const Problem &problem,
                          const ExactSearchConfig &cfg = ExactSearchConfig{},
                          ExactSearchStats *outStats = nullptr);

/**
 * Group 2.1: Best-First A* Search with admissible open-path lower bound and Pareto dominance.
 * - First goal state popped from the min-heap is guaranteed globally optimal.
 * - Supports N <= cfg.maxAStarN (default 60) with time and memory caps.
 */
Solution solveAStar(const Problem &problem,
                    const ExactSearchConfig &cfg = ExactSearchConfig{},
                    ExactSearchStats *outStats = nullptr);

/**
 * Group 2.2: Beam Search (Width-bounded layered search) for Open-TSPTW.
 * - Scales to all problem sizes (N = 1..1000) using compact bitsets, lookahead feasibility
 *   checks on the most urgent unvisited customers, and state deduplication per layer.
 */
Solution solveBeamSearch(const Problem &problem,
                         const ExactSearchConfig &cfg = ExactSearchConfig{},
                         ExactSearchStats *outStats = nullptr);

#endif
