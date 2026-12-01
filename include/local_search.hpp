#ifndef LOCAL_SEARCH_HPP
#define LOCAL_SEARCH_HPP

#include "problem.hpp"
#include "solution.hpp"
#include "utils.hpp"
#include <cstdint>
#include <random>
#include <vector>

/**
 * Variable Neighborhood Descent (VND) local search engine for Open-TSPTW:
 * - Tightens customer time windows `[tightE, tightL]` via exact Open-TSPTW constraint
 *   propagation (Dumas et al., 1995), precomputing pairwise `compatible(u, v)` and
 *   `K`-nearest `Candidate Lists` to prune infeasible and non-promising moves up to N = 1000.
 * - Maintains Savelsbergh `O(1)` backward `maxLatestStart` slack so every candidate move
 *   verifies downstream route feasibility in `O(1)` after the modified subsegment.
 * - Explores four feasibility-preserving neighborhoods across all problem sizes:
 *     1. `relocate`  (1-shift)     : Relocates a single customer to another position.
 *     2. `orOpt`     (Or-opt-2/3)  : Relocates a contiguous block of 2 or 3 customers
 *                                    while preserving internal time-window orientation.
 *     3. `twoOpt`    (2-opt)       : Reverses a contiguous route subsegment.
 *     4. `swapMoves` (2-exchange)  : Exchanges the positions of two customers.
 */
class LocalSearchEngine {
public:
    explicit LocalSearchEngine(const Problem &prob, int candidateK = 40);

    bool isCompatible(int u, int v) const noexcept {
        return compatible_[static_cast<size_t>(u) * (prob_.n + 1) + v] != 0;
    }

    int64_t tightenedEarliest(int u) const noexcept { return tightE_[u]; }
    int64_t tightenedLatest(int u) const noexcept { return tightL_[u]; }

    bool relocate(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec);
    bool orOpt(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec);
    bool swapMoves(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec);
    bool twoOpt(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec);

    bool runVND(Solution &sol, std::mt19937 &rng, const Timer &timer, double timeLimitSec);

private:
    const Problem &prob_;
    int candidateK_ = 40;
    std::vector<int64_t> tightE_;
    std::vector<int64_t> tightL_;
    std::vector<uint8_t> compatible_;
    std::vector<std::vector<int>> candidates_;

    std::vector<int> activeIndices_;
    std::vector<int> posOfNode_;
    std::vector<int64_t> fwdEdgePrefix_;
    std::vector<int64_t> revEdgePrefix_;
    std::vector<int64_t> maxLatestStart_;

    void tightenTimeWindows();
    void rebuildMaxLatestStart(const Solution &sol) noexcept;
    void updateMaxLatestStart(const Solution &sol, int minPos, int maxPos) noexcept;

    bool isRelocateFeasible(const Solution &sol, int fromPos, int toPos) const noexcept;
    void applyRelocate(Solution &sol, int fromPos, int toPos, int64_t deltaCost) noexcept;

    bool isOrOptFeasible(const Solution &sol, int fromPos, int segLen, int insBefore) const noexcept;
    void applyOrOpt(Solution &sol, int fromPos, int segLen, int insBefore, int64_t deltaCost) noexcept;
    bool runOrOptPass(Solution &sol, int segLen, std::mt19937 &rng, const Timer &timer, double timeLimitSec);

    bool isSwapFeasible(const Solution &sol, int i, int j) const noexcept;
    void applySwap(Solution &sol, int i, int j, int64_t deltaCost) noexcept;

    int check2OptFeasibility(const Solution &sol, int l, int r) const noexcept;
    void apply2Opt(Solution &sol, int l, int r, int64_t deltaCost) noexcept;
    void rebuildEdgePrefixes(const Solution &sol) noexcept;
};

bool improveWithLocalSearch(const Problem &prob,
                            Solution &sol,
                            uint32_t seed = 42,
                            double timeLimitSec = 1.0);

#endif
