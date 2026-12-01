#ifndef BASELINE_PHASE1_FEASIBILITY_HPP
#define BASELINE_PHASE1_FEASIBILITY_HPP

#include "gvns_model.hpp"
#include <random>

namespace baseline {

/**
 * Phase 1 Feasibility Search of da Silva & Urrutia (2010) (`TSPTWCons`):
 * - Starts from a random permutation `tour[1..n]` (`tour[0] = 0`) and minimizes
 *   cumulative time-window tardiness `P(tour)` down to zero.
 * - Combines partitioned `1-shift` local search over violated (`U`) and satisfied (`F`)
 *   positions with VNS shaking (`level = 1 .. n/2`) and incremental suffix updates.
 */
class Phase1Feasibility {
public:
    explicit Phase1Feasibility(const Instance &inst);

    RouteSolution construct(std::mt19937 &rng,
                            const WallTimer &timer,
                            double timeLimitSec);

private:
    const Instance &inst_;
    std::vector<int64_t> finishPrefix_;
    std::vector<int64_t> penaltyPrefix_;
    int dirtyFromPos_ = 0;

    std::vector<int> violatedPositions_;
    std::vector<int> satisfiedPositions_;

    RouteSolution createRandomTour(std::mt19937 &rng);
    int64_t recomputePenaltyIncremental(const std::vector<int> &tour) noexcept;
    void shiftAndMarkDirty(std::vector<int> &tour, int fromPos, int toPos) noexcept;
    void partitionPositions(const std::vector<int> &tour) noexcept;
    int64_t runPenaltyLocalSearch(std::vector<int> &tour,
                                  std::mt19937 &rng,
                                  const WallTimer &timer,
                                  double timeLimitSec) noexcept;
};

}

#endif
