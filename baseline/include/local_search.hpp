#ifndef BASELINE_LOCAL_SEARCH_HPP
#define BASELINE_LOCAL_SEARCH_HPP

#include "gvns_model.hpp"
#include <random>

namespace baseline {

/**
 * Phase 2 feasibility-preserving local search operators (da Silva & Urrutia, 2010):
 * - `Local1Shift` : Randomized first-improvement `1-shift` (relocate) operator.
 * - `Local2Opt`   : Randomized first-improvement `2-opt` segment reversal adapted
 *                   for Open-TSPTW with separated service durations and travel costs.
 * - `LocalVND`    : Variable Neighborhood Descent alternating `Local1Shift` and `Local2Opt`.
 */
class Local1Shift {
public:
    explicit Local1Shift(const Instance &inst);

    void improve(RouteSolution &sol,
                 std::mt19937 &rng,
                 const WallTimer &timer,
                 double timeLimitSec);

    static bool isShiftFeasible(const Instance &inst,
                                const RouteSolution &sol,
                                int fromPos,
                                int toPos) noexcept;

    static void applyFeasibleShift(const Instance &inst,
                                   RouteSolution &sol,
                                   int fromPos,
                                   int toPos,
                                   int64_t deltaCost) noexcept;

private:
    const Instance &inst_;
    std::vector<int> candidatePositions_;

    int tryImprovePosition(RouteSolution &sol, int fromPos) noexcept;
};

class Local2Opt {
public:
    explicit Local2Opt(const Instance &inst);

    void improve(RouteSolution &sol,
                 std::mt19937 &rng,
                 const WallTimer &timer,
                 double timeLimitSec);

private:
    const Instance &inst_;
    std::vector<int> candidateCuts_;
    std::vector<int64_t> fwdCostPrefix_;
    std::vector<int64_t> revCostPrefix_;

    void rebuildEdgeCostPrefixes(const RouteSolution &sol) noexcept;
    int check2OptFeasibility(const RouteSolution &sol, int i, int j) const noexcept;
    void applyFeasible2Opt(RouteSolution &sol, int i, int j, int64_t deltaCost) noexcept;
};

class LocalVND {
public:
    explicit LocalVND(const Instance &inst);

    void improve(RouteSolution &sol,
                 std::mt19937 &rng,
                 const WallTimer &timer,
                 double timeLimitSec);

private:
    Local1Shift shiftSearch_;
    Local2Opt twoOptSearch_;
};

}

#endif
