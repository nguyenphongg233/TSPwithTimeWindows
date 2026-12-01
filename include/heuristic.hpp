#ifndef HEURISTIC_HPP
#define HEURISTIC_HPP

#include "problem.hpp"
#include "solution.hpp"
#include <cstdint>

/**
 * Constructive heuristics for generating initial Open-TSPTW solutions:
 * - `nearestFeasibleNeighbor` : Lookahead nearest-neighbor heuristic checking feasibility
 *                               against the 25 most urgent unvisited customers.
 * - `greedyInsertion`         : Multi-order sequential insertion with route compression and ejection repair.
 * - `buildInitialSolution`    : Randomized multi-start portfolio bounded by `maxInitTimeSec`
 *                               to avoid starving downstream metaheuristic search on large instances.
 */
Solution nearestFeasibleNeighbor(const Problem &problem, uint32_t seed = 0);
Solution greedyInsertion(const Problem &problem, uint32_t seed = 0);
Solution buildInitialSolution(const Problem &problem,
                              uint32_t baseSeed = 42,
                              double maxInitTimeSec = 0.35);

#endif
