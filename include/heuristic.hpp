#ifndef HEURISTIC_HPP
#define HEURISTIC_HPP

#include "problem.hpp"
#include "solution.hpp"
#include "spatio_temporal_graph.hpp"
#include <cstdint>

/**
 * Single-threaded constructive initializers for Open- and XL-TSPTW:
 * - `nearestFeasibleNeighbor` : Urgency-guided nearest-neighbor lookahead (`O(K * N)` when
 *                               backed by `SpatioTemporalGraph` on `XL-TSPTW` instances).
 * - `greedyInsertion`         : Multi-order sequential insertion with slack-aware compression.
 * - `buildInitialSolution`    : Bounded multi-start portfolio scalable up to `N = 20,000`.
 */
Solution nearestFeasibleNeighbor(const Problem &problem,
                                 uint32_t seed = 0,
                                 const SpatioTemporalGraph *graph = nullptr);

Solution greedyInsertion(const Problem &problem, uint32_t seed = 0);

Solution buildInitialSolution(const Problem &problem,
                              uint32_t baseSeed = 42,
                              double maxInitTimeSec = 0.35,
                              const SpatioTemporalGraph *graph = nullptr);

#endif
