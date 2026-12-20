#ifndef SPATIO_TEMPORAL_GRAPH_HPP
#define SPATIO_TEMPORAL_GRAPH_HPP

#include "problem.hpp"
#include <cstdint>
#include <vector>

/**
 * Directed Spatio-Temporal Candidate Graph for symmetric and asymmetric TSPTW:
 * - Performs exact 3-pass Open-TSPTW time-window constraint propagation (`[tightE, tightL]`,
 *   Dumas et al., 1995) and builds the exact `compatible(u, v)` matrix.
 * - Constructs separate directed outgoing (`outCandidates`) and incoming (`inCandidates`)
 *   candidate lists combining spatial proximity and temporal compatibility.
 */
class SpatioTemporalGraph {
public:
    explicit SpatioTemporalGraph(const Problem &prob, int candidateK = 48);

    int n() const noexcept { return prob_.n; }
    int candidateK() const noexcept { return candidateK_; }

    int64_t tightenedEarliest(int u) const noexcept { return tightE_[u]; }
    int64_t tightenedLatest(int u) const noexcept { return tightL_[u]; }

    bool isCompatible(int u, int v) const noexcept {
        if (u == v || v <= 0 || u < 0 || u > prob_.n || v > prob_.n) return false;
        return compatible_[static_cast<size_t>(u) * (prob_.n + 1) + v] != 0;
    }

    const std::vector<int> &outCandidates(int u) const noexcept { return outCandidates_[u]; }
    const std::vector<int> &inCandidates(int v) const noexcept { return inCandidates_[v]; }
    const std::vector<int> &urgentOrder() const noexcept { return urgentOrder_; }

private:
    const Problem &prob_;
    int candidateK_ = 48;
    std::vector<int64_t> tightE_;
    std::vector<int64_t> tightL_;
    std::vector<uint8_t> compatible_;
    std::vector<std::vector<int>> outCandidates_;
    std::vector<std::vector<int>> inCandidates_;
    std::vector<int> urgentOrder_;

    void buildDenseExact();
};

#endif
