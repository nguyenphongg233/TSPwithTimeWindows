#ifndef ALNS_HPP
#define ALNS_HPP

#include "problem.hpp"
#include "solution.hpp"
#include "utils.hpp"
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

/**
 * Base class for ALNS Destroy and Repair operators:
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

    virtual void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) = 0;

    void recordUse(double reward, bool isNewBest) noexcept {
        periodUses++;
        totalUses++;
        periodScore += reward;
        totalScore += reward;
        if (isNewBest) bestFound++;
    }

    void print() const {
        std::cerr << "OperatorName = " << name << " | uses = " << totalUses << " | best = " << bestFound << " | score = " << totalScore << " | weight = " << weight << "\n";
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

struct WorstRemoval : public DestroyOperator {
    WorstRemoval() : DestroyOperator("Worst Removal") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct SegmentRemoval : public DestroyOperator {
    SegmentRemoval() : DestroyOperator("Segment Removal") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct RelatedRemoval : public DestroyOperator {
    const Problem *cachedProb = nullptr;
    int cachedN = -1;
    double invMaxTravel = 1.0;
    double invMaxTimeSpan = 1.0;

    RelatedRemoval() : DestroyOperator("Related Removal") {}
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

/**
 * TSPTW-specific waiting-slack destroy operator:
 * - Targets customers incurring high early-arrival waiting time (`max(0, e_u - arrival_u)`)
 *   and predecessors immediately preceding waiting bottlenecks so Repair can fill dead time.
 */
struct WaitingTimeRemoval : public DestroyOperator {
    WaitingTimeRemoval() : DestroyOperator("Waiting Removal") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct GreedyInsertion : public RepairOperator {
    GreedyInsertion() : RepairOperator("Greedy Insertion") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct TwoRegretInsertion : public RepairOperator {
    TwoRegretInsertion() : RepairOperator("Two Regret Insertion") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

struct ThreeRegretInsertion : public RepairOperator {
    ThreeRegretInsertion() : RepairOperator("Three Regret Insertion") {}
    void apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) override;
};

/**
 * Bounded Top-K Elite Pool maintaining up to `capacity` (default 20) distinct feasible
 * solutions ordered by descending `travelCost` (worst elite at index 0, best elite at back):
 * - Enforces route uniqueness so duplicate tours never crowd out diverse basins.
 * - Supports `O(1)` worst-elite threshold checks at `entries.front()` and random sampling
 *   during stagnation restarts (30% elite continuation vs. 70% diversified restart).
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

private:
    int capacity_ = 20;
    std::vector<Solution> entries_;

    static bool hasHigherCost(const Solution &a, const Solution &b) noexcept;
};

/**
 * Adaptive Large Neighborhood Search (ALNS) hybridized with VND local search and Elite Pool:
 * - Default configuration deploys 7 core operators selected via Ablation Study:
 *   4 Destroy (`Random`, `Segment`, `Related/Shaw`, `EliteEdge Removal`) and 3 Repair
 *   (`Greedy`, `Two-Regret`, `Three-Regret Insertion`) with Savelsbergh `O(1)` backward slack.
 * - Intensifies promising candidates via 4-neighborhood VND (`relocate`, `orOpt`, `twoOpt`, `swapMoves`),
 *   bounds multi-start initialization budget (`maxInitTimeSec`), and maintains a Top-20 `ElitePool`
 *   for 30% elite restart continuation vs. 70% diversified restart.
 */
struct ALNS {
    const Problem &prob;
    SolverConfig cfg;
    Solution currentSol;
    Solution bestSol;
    ElitePool elitePool;
    std::mt19937 rng;
    std::string logFilePath;

    std::vector<std::unique_ptr<DestroyOperator>> destroyOperators;
    std::vector<std::unique_ptr<RepairOperator>> repairOperators;

    explicit ALNS(const Problem &prob, const SolverConfig &cfg = SolverConfig{}, std::string logFilePath = "");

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

Solution solveALNS(const Problem &problem, const SolverConfig &cfg = SolverConfig{}, const std::string &logFilePath = "");

#endif
