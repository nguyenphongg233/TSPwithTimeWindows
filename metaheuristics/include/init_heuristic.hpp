#ifndef METAHEURISTICS_INIT_HEURISTIC_HPP
#define METAHEURISTICS_INIT_HEURISTIC_HPP

#include "model.hpp"
#include <cstdint>

namespace metaheuristics {

/**
 * Constructive multi-start initializer for Open-TSPTW:
 * - Evaluates deterministic time-window orderings (EDD / earliest-start) plus
 *   randomized lookahead nearest-feasible and greedy insertion trials within `maxTimeSec`.
 * - Returns the best feasible route found (`penalty == 0`), or the minimum-penalty
 *   infeasible route when feasibility requires downstream metaheuristic repair.
 */
RouteSolution buildInitialSolution(const Instance &inst,
                                   uint32_t seed = 42,
                                   double maxTimeSec = 0.25);

} // namespace metaheuristics

#endif
