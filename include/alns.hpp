#ifndef ALNS_HPP
#define ALNS_HPP

#include "problem.hpp"
#include "solution.hpp"
#include "spatio_temporal_graph.hpp"
#include "telemetry.hpp"
#include "utils.hpp"
#include <csignal>
#include <cstdint>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

/**
 * Base class for single-threaded ALNS Destroy and Repair operators:
 * - Tracks invocation counts, period/cumulative rewards, and adaptive weights
 *   used by Roulette Wheel operator selection.
 */
struct Operator {
    std::string name;
    double weight      = 1.0;
    double periodScore = 0.0;
    int periodUses     = 0;
    double totalScore  = 0.0;
    int totalUses      = 0;
    int bestFound      = 0;

    Operator() : name("Operator") {}
    explicit Operator(std::string name) : name(std::move(name)) {}
    virtual ~Operator() = default;

    virtual void apply(Solution &sol,
                       const Problem &prob,
                       std::vector<int> &removed,
                       int removeCount,
                       std::mt19937 &rng) = 0;

    void recordUse(double reward, bool isNewBest) noexcept {
        periodUses++;
        totalUses++;
        periodScore += reward;
        totalScore += reward;
        if (isNewBest) bestFound++;
    }

    void print() const {
        std::cerr << "OperatorName = " << name << " | uses = " << totalUses
                  << " | best = " << bestFound << " | score = " << totalScore
                  << " | weight = " << weight << "\n";
    }
};

struct DestroyOperator : public Operator {
    using Operator::Operator;
    DestroyOperator() : Operator("DestroyOperator") {}
};

struct RepairOperator : public Operator {
    using Operator::Operator;
    RepairOperator() : Operator("RepairOperator") {}
};

struct RandomRemoval : public DestroyOperator {
    RandomRemoval() : DestroyOperator("Random Removal") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct SegmentRemoval : public DestroyOperator {
    SegmentRemoval() : DestroyOperator("Segment Removal") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct RelatedRemoval : public DestroyOperator {
    const SpatioTemporalGraph *graph = nullptr;
    int cachedN                      = -1;
    double invMaxTravel              = 1.0;
    double invMaxTimeSpan            = 1.0;

    explicit RelatedRemoval(const SpatioTemporalGraph *g = nullptr)
        : DestroyOperator("Related Removal"), graph(g) {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

class ElitePool;

/**
 * Path-relinking / edge-difference destroy operator guided by `ElitePool`:
 * - Compares `sol` against a distinct reference tour sampled from `ElitePool`,
 *   preserving shared backbone arcs while preferentially removing customers
 *   whose incident incoming/outgoing edges disagree with the elite reference.
 */
struct EliteEdgeRemoval : public DestroyOperator {
    const ElitePool *elitePool = nullptr;

    explicit EliteEdgeRemoval(const ElitePool *pool = nullptr)
        : DestroyOperator("Elite Edge Removal"), elitePool(pool) {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct GreedyInsertion : public RepairOperator {
    const SpatioTemporalGraph *graph = nullptr;

    explicit GreedyInsertion(const SpatioTemporalGraph *g = nullptr)
        : RepairOperator("Greedy Insertion"), graph(g) {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

/**
 * Incremental Waiting-Barrier `2-Regret` Insertion operator:
 * - Caches Top-3 insertion positions per uninserted customer and exploits forward
 *   waiting-slack absorption plus backward Savelsbergh slack termination so each
 *   insertion only re-evaluates the localized affected interval `[bwdStart, fwdEnd + 1]`.
 */
struct TwoRegretInsertion : public RepairOperator {
    const SpatioTemporalGraph *graph = nullptr;

    explicit TwoRegretInsertion(const SpatioTemporalGraph *g = nullptr)
        : RepairOperator("Two Regret Insertion"), graph(g) {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

/**
 * Incremental Waiting-Barrier `3-Regret` Insertion operator:
 * - Extends the incremental localized invalidation cache to 3-regret lookahead.
 */
struct ThreeRegretInsertion : public RepairOperator {
    const SpatioTemporalGraph *graph = nullptr;

    explicit ThreeRegretInsertion(const SpatioTemporalGraph *g = nullptr)
        : RepairOperator("Three Regret Insertion"), graph(g) {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

/**
 * Bounded Top-K Elite Pool with `O(1)` 64-bit Zobrist directed-arc uniqueness hashing:
 * - Maintains up to `capacity` distinct feasible tours ordered by descending `travelCost`
 *   (worst elite at index 0, best elite at back).
 */
class ElitePool {
public:
    explicit ElitePool(int capacity = 20);

    void setCapacity(int capacity);
    bool tryInsert(const Solution &sol);
    const Solution &sample(std::mt19937 &rng) const;

    bool empty() const noexcept { return entries_.empty(); }
    int size() const noexcept { return static_cast<int>(entries_.size()); }
    int capacity() const noexcept { return capacity_; }
    const std::vector<Solution> &entries() const noexcept { return entries_; }

    static uint64_t computeZobristHash(const std::vector<int> &route) noexcept;

private:
    int capacity_ = 20;
    std::vector<Solution> entries_;
    std::vector<uint64_t> hashes_;

    static bool hasHigherCost(const Solution &a, const Solution &b) noexcept;
};

/**
 * Exact Zobrist Prefix-Synchronized Time-Window Partition Crossover (`TW-PX`):
 * - Identifies common customer-set prefix cutpoints between `parentA` and `parentB` in `O(N)`
 *   via 64-bit set-XOR hashing, summarizes differing subpaths via `BiSegment` (`TimeWarpMonoid`),
 *   and runs Pareto dynamic programming over `(completionTime, travelCost)` to construct
 *   the globally best feasible hybrid offspring across up to `2^m` combinations.
 */
bool applyPartitionCrossover(const Problem &prob,
                             const Solution &parentA,
                             const Solution &parentB,
                             Solution &offspringOut);

/**
 * Single-threaded Adaptive Large Neighborhood Search v2 (`7-Ops` + `4-VND` + `XL-TSPTW` Engine):
 * - Combines `SpatioTemporalGraph` (`O(N log N)` / `O(K * N)`), Incremental Waiting-Barrier
 *   `k-Regret` Repair, Directed 4-Neighborhood VND with `Selective DLB`, and Exact Zobrist
 *   Prefix-Synchronized `TW-PX` Partition Crossover (`BiSegment` + Pareto DP).
 * - Optionally accepts a non-owning `TelemetrySink*` for zero-overhead JSONL streaming and a
 *   signal-safe `stopFlag` for graceful `SIGINT`/`SIGTERM` cancellation without perturbing PRNG state.
 */
struct ALNS {
    const Problem &prob;
    SolverConfig cfg;
    std::shared_ptr<SpatioTemporalGraph> graph;
    Solution currentSol;
    Solution bestSol;
    ElitePool elitePool;
    std::mt19937 rng;
    std::string logFilePath;
    TelemetrySink *telemetry;
    const volatile std::sig_atomic_t *stopFlag;

    std::vector<std::unique_ptr<DestroyOperator>> destroyOperators;
    std::vector<std::unique_ptr<RepairOperator>> repairOperators;

    explicit ALNS(const Problem &prob,
                  const SolverConfig &cfg = SolverConfig{},
                  std::string logFilePath = "",
                  TelemetrySink *telemetry = nullptr,
                  const volatile std::sig_atomic_t *stopFlag = nullptr);

    void addDestroy(std::unique_ptr<DestroyOperator> op) {
        destroyOperators.push_back(std::move(op));
    }
    void addRepair(std::unique_ptr<RepairOperator> op) {
        repairOperators.push_back(std::move(op));
    }

    int selectDestroyOperator();
    int selectRepairOperator();
    void updateWeights(double reactionFactor = 0.2);

    Solution solve();
};

Solution solveALNS(const Problem &problem,
                   const SolverConfig &cfg = SolverConfig{},
                   const std::string &logFilePath = "",
                   TelemetrySink *telemetry = nullptr,
                   const volatile std::sig_atomic_t *stopFlag = nullptr);

#endif
