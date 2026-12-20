#ifndef TABU_SEARCH_HPP
#define TABU_SEARCH_HPP

#include "problem.hpp"
#include "solution.hpp"
#include "utils.hpp"
#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

/**
 * Hyperparameters and ablation flags for the Granular Reactive Tabu Search
 * with Path Relinking (GRTS-PR) solver for Open-TSPTW (`open_travel_v2`).
 *
 * Feature flags allow clean ablation across five progressive tiers:
 *   V1 (Base CBLS-TS)        : All flags false (O(N) penalty, full scan, fixed alpha & tenure)
 *   V2 (+ Time-Warp Monoid)  : useTimeWarpO1 + useOrOptAndSwap
 *   V3 (+ Granular + Osc)    : + useGranularSearch + useOscillation
 *   V4 (+ Reactive + Div)    : + useReactiveTabu + useDiversification
 *   V5 (Full GRTS-PR)        : + usePathRelinking + useEjectionChain
 */
enum class MoveStrategy : uint8_t {
    Union = 0,       // Scan all active neighborhoods every iteration
    RoundRobin = 1,  // Rotate 1 neighborhood every fixed block of iterations
    TokenRing = 2    // Stay on 1 neighborhood until stagnant, then advance ring
};

struct TabuConfig {
    uint32_t seed           = 42;
    double timeLimitSec     = 60.0;

    // --- Feature Flags (Ablation V1 -> V6) ---
    bool useTimeWarpO1      = true;
    bool useOrOptAndSwap    = true;
    bool useRevOrOpt        = true;
    bool useGranularSearch  = true;
    bool useOscillation     = true;
    bool useReactiveTabu    = true;
    bool useDiversification = true;
    bool usePathRelinking    = true;
    bool useEjectionChain    = true;
    bool useDoubleBridgeEsc  = true;
    bool useAdaptiveWindowK  = true;
    bool useDestroyRepairEsc = true;
    MoveStrategy moveStrategy = MoveStrategy::TokenRing;

    // --- Granular & Neighborhood ---
    int candidateK          = 28;
    int maxCandidateK       = 64;

    // --- Strategic Oscillation (Penalty alpha) ---
    double initAlpha        = 8.0;
    double minAlpha         = 0.25;
    double maxAlpha         = 5000.0;
    double oscDelta         = 0.15;

    // --- Tabu Tenure & Reactive TS ---
    int minTenure           = 7;
    int maxTenure           = 45;
    double reactiveInc      = 1.25;
    double reactiveDec      = 0.90;
    int cycleEscapeLimit    = 5;

    // --- Long-Term Diversification ---
    double divLambda        = 0.015;

    // --- Elite Set & Path Relinking ---
    int eliteCapacity       = 12;
    double minEliteDiffRate = 0.03;
    int prStagnationIters   = 300;

    static TabuConfig presetV1(uint32_t seed = 42, double timeLimit = 60.0) {
        TabuConfig c;
        c.seed = seed;
        c.timeLimitSec = timeLimit;
        c.useTimeWarpO1      = false;
        c.useOrOptAndSwap    = false;
        c.useRevOrOpt        = false;
        c.useGranularSearch  = false;
        c.useOscillation     = false;
        c.useReactiveTabu    = false;
        c.useDiversification = false;
        c.usePathRelinking    = false;
        c.useEjectionChain    = false;
        c.useDoubleBridgeEsc  = false;
        c.useAdaptiveWindowK  = false;
        c.useDestroyRepairEsc = false;
        c.moveStrategy        = MoveStrategy::Union;
        return c;
    }

    static TabuConfig presetV2(uint32_t seed = 42, double timeLimit = 60.0) {
        TabuConfig c = presetV1(seed, timeLimit);
        c.useTimeWarpO1   = true;
        c.useOrOptAndSwap = true;
        return c;
    }

    static TabuConfig presetV3(uint32_t seed = 42, double timeLimit = 60.0) {
        TabuConfig c = presetV2(seed, timeLimit);
        c.useGranularSearch = true;
        c.useOscillation    = true;
        return c;
    }

    static TabuConfig presetV4(uint32_t seed = 42, double timeLimit = 60.0) {
        TabuConfig c = presetV3(seed, timeLimit);
        c.useReactiveTabu    = true;
        c.useDiversification = true;
        return c;
    }

    static TabuConfig presetV5(uint32_t seed = 42, double timeLimit = 60.0) {
        TabuConfig c = presetV4(seed, timeLimit);
        c.usePathRelinking = true;
        c.useEjectionChain = true;
        return c;
    }

    static TabuConfig presetV6(uint32_t seed = 42, double timeLimit = 60.0) {
        TabuConfig c = presetV5(seed, timeLimit);
        c.useRevOrOpt         = true;
        c.useDoubleBridgeEsc  = true;
        c.useAdaptiveWindowK  = true;
        c.useDestroyRepairEsc = true;
        c.moveStrategy        = MoveStrategy::TokenRing;
        return c;
    }
};

/**
 * Associative Time-Warp Monoid summary for a contiguous subsequence of nodes
 * (Nagata et al., 2010; Vidal et al., 2013), adapted to Open-TSPTW (`open_travel_v2`):
 * - Node `0` (depot): e=0, l=0, s=0 -> duration=0, earliest=0, latest=0.
 * - Customer `u`: service s_u, earliest start e_u, latest start b_u = l_u - s_u.
 * - Exact feasibility equivalence: timeWarp == 0 iff the full tour starting at depot 0
 *   satisfies F_k <= l_{tour[k]} for every customer k = 1..N.
 */
struct SegmentSummary {
    int first        = 0;
    int last         = 0;
    int64_t cost     = 0;
    int64_t duration = 0;
    int64_t timeWarp = 0;
    int64_t earliest = 0;
    int64_t latest   = 0;

    static SegmentSummary fromNode(int u, const Problem &prob) noexcept {
        SegmentSummary seg;
        seg.first = u;
        seg.last  = u;
        seg.cost  = 0;
        if (u == 0) {
            seg.duration = 0;
            seg.timeWarp = 0;
            seg.earliest = 0;
            seg.latest   = 0;
        } else {
            const auto &c = prob.customers[u];
            seg.duration = c.s;
            seg.timeWarp = 0;
            seg.earliest = c.e;
            seg.latest   = static_cast<int64_t>(c.l) - static_cast<int64_t>(c.s);
        }
        return seg;
    }
};

/**
 * O(1) associative concatenation of two contiguous subsequences `a` followed by `b`.
 */
inline SegmentSummary concatSegments(const SegmentSummary &a,
                                     const SegmentSummary &b,
                                     const Problem &prob) noexcept {
    const int64_t t       = prob.getTravel(a.last, b.first);
    const int64_t delta   = a.duration - a.timeWarp + t;
    const int64_t deltaWT = std::max<int64_t>(0, b.earliest - a.latest - delta);
    const int64_t deltaTW = std::max<int64_t>(0, a.earliest + delta - b.latest);

    SegmentSummary res;
    res.first    = a.first;
    res.last     = b.last;
    res.cost     = a.cost + b.cost + t;
    res.duration = a.duration + b.duration + t + deltaWT;
    res.timeWarp = a.timeWarp + b.timeWarp + deltaTW;
    res.earliest = std::max(a.earliest, b.earliest - delta) - deltaWT;
    res.latest   = std::min(a.latest,   b.latest   - delta) + deltaTW;
    return res;
}

/**
 * Fast route-level Time-Warp index built in O(N) per accepted move:
 * - O(1) prefix (`pref`), suffix (`suff`), and short Or-opt blocks (`block2`, `block3`).
 * - O(log N) arbitrary forward (`queryFwd`) and reversed (`queryRev`) segment queries
 *   backed by a cache-friendly iterative Segment Tree (~160 KB at N = 1000).
 * - Evaluates Relocate, Or-opt(2/3), Swap, and asymmetric 2-opt with exact
 *   (travelCost, timeWarp) without O(N^2) memory or O(N) tail scans.
 */
class RouteTimeWarpIndex {
public:
    RouteTimeWarpIndex() = default;

    void build(const std::vector<int> &tour, const Problem &prob);

    const SegmentSummary &fullSummary() const noexcept { return pref_[n_]; }
    const SegmentSummary &prefix(int k) const noexcept { return pref_[k]; }
    const SegmentSummary &suffix(int k) const noexcept { return suff_[k]; }
    const SegmentSummary &nodeSummary(int idx) const noexcept { return tree_[size_ + idx].fwd; }

    SegmentSummary queryFwd(int l, int r, const Problem &prob) const noexcept;
    SegmentSummary queryRev(int l, int r, const Problem &prob) const noexcept;

    SegmentSummary evalRelocate(int fromPos, int afterPos, const Problem &prob) const noexcept;
    SegmentSummary evalOrOpt(int fromPos, int len, int afterPos, const Problem &prob) const noexcept;
    SegmentSummary evalRevOrOpt(int fromPos, int len, int afterPos, const Problem &prob) const noexcept;
    SegmentSummary evalSwap(int i, int j, const Problem &prob) const noexcept;
    SegmentSummary evalTwoOpt(int l, int r, const Problem &prob) const noexcept;

    // Exact O(1) travel-cost evaluation (supports asymmetric matrix) for lossless
    // lower-bound pruning BEFORE touching the Segment Tree.
    int64_t evalRelocateCostO1(const std::vector<int> &tour, int fromPos, int afterPos, const Problem &prob) const noexcept;
    int64_t evalOrOptCostO1(const std::vector<int> &tour, int fromPos, int len, int afterPos, const Problem &prob) const noexcept;
    int64_t evalRevOrOptCostO1(const std::vector<int> &tour, int fromPos, int len, int afterPos, const Problem &prob) const noexcept;
    int64_t evalSwapCostO1(const std::vector<int> &tour, int i, int j, const Problem &prob) const noexcept;
    int64_t evalTwoOptCostO1(const std::vector<int> &tour, int l, int r, const Problem &prob) const noexcept;

private:
    struct SegNode {
        SegmentSummary fwd;
        SegmentSummary rev;
        bool valid = false;
    };

    int n_    = 0;
    int size_ = 1;
    std::vector<SegmentSummary> pref_;
    std::vector<SegmentSummary> suff_;
    std::vector<SegmentSummary> block2_;
    std::vector<SegmentSummary> block3_;
    std::vector<SegmentSummary> revBlock2_;
    std::vector<SegmentSummary> revBlock3_;
    std::vector<int64_t> fwdCostPref_;
    std::vector<int64_t> revCostPref_;
    std::vector<SegNode> tree_;
};

/**
 * Direct O(N) Time-Warp evaluation of an Open-TSPTW tour `tour[0..N]` (tour[0] = 0).
 * Used both for V1 ablation (naive CBLS) and for unit-test cross-checking.
 */
SegmentSummary evaluateTourTimeWarpLinear(const std::vector<int> &tour, const Problem &prob) noexcept;

/**
 * Open-TSPTW preprocessor:
 * - Tightens customer time windows `[tightE, tightL]` while preserving 100% of
 *   feasible Open-TSPTW permutations (accounting for the fact that the last customer
 *   does not return to depot 0).
 * - Computes pairwise compatibility matrix and spatio-temporal Granular Candidate Lists.
 */
struct GranularPreprocessor {
    int n = 0;
    std::vector<int64_t> tightE;
    std::vector<int64_t> tightL;
    std::vector<uint8_t> compatible;
    std::vector<std::vector<int>> fwdCandidates;
    std::vector<std::vector<int>> bwdCandidates;
    double avgEdgeCost = 1.0;
    double widthRatio  = 0.0;

    void build(const Problem &prob, int maxK);

    bool isCompatible(int u, int v) const noexcept {
        return compatible[static_cast<size_t>(u) * (n + 1) + v] != 0;
    }
};

enum class TabuMoveType : uint8_t {
    None = 0,
    Relocate,
    OrOpt2,
    OrOpt3,
    RevOrOpt2,
    RevOrOpt3,
    Swap,
    TwoOpt
};

struct TabuArc {
    int u = -1;
    int v = -1;
};

struct TabuMove {
    TabuMoveType type = TabuMoveType::None;
    int i             = -1;
    int j             = -1;
    int64_t newCost   = 0;
    int64_t newTW     = 0;
    double penObj     = 0.0;
    double evalScore  = 0.0;
    bool isTabu       = false;
    bool isAspiration = false;

    int numRemoved = 0;
    int numAdded   = 0;
    TabuArc removed[4];
    TabuArc added[4];
};

/**
 * Unified Tabu Search memory module:
 * - Short-term Edge-Based Tabu Matrix (`tabuUntil[u][v]`).
 * - 64-bit Zobrist Hashing with O(1) incremental update & cycle detection for Reactive TS.
 * - Long-term Edge Frequency table (`edgeFreq[u][v]`) for diversification.
 */
struct TabuMemory {
    int n = 0;
    int currentTenure    = 15;
    int minTenure        = 7;
    int maxTenure        = 45;
    int lastCycleIter    = 0;
    int recentCycleCount = 0;

    std::vector<int> tabuUntil;
    std::vector<uint64_t> edgeHash;
    std::vector<int> edgeFreq;
    uint64_t currentHash = 0;
    std::unordered_map<uint64_t, int> visitedHashLastIter;

    void init(int nNodes, uint32_t seed, int minT, int maxT);
    uint64_t computeTourHash(const std::vector<int> &tour) const noexcept;
    uint64_t arcHash(int u, int v) const noexcept {
        return edgeHash[static_cast<size_t>(u) * (n + 1) + v];
    }
    uint64_t computeDeltaHash(uint64_t oldHash,
                              const TabuArc *removed, int numRem,
                              const TabuArc *added, int numAdd) const noexcept;

    bool isArcTabu(int u, int v, int iter) const noexcept {
        return tabuUntil[static_cast<size_t>(u) * (n + 1) + v] > iter;
    }

    int arcFreq(int u, int v) const noexcept {
        return edgeFreq[static_cast<size_t>(u) * (n + 1) + v];
    }

    // Returns true if Reactive TS signals that an Escape perturbation should fire.
    bool recordMoveAndReact(const TabuMove &m,
                            int iter,
                            uint64_t newHash,
                            const TabuConfig &cfg);
};

struct EliteTour {
    std::vector<int> tour;
    int64_t travelCost = 0;
    uint64_t hash      = 0;
};

/**
 * Bounded diverse Elite Set ordered by ascending travelCost (best at front, worst at back).
 * Enforces minimum Broken-Pairs arc dissimilarity to maintain diverse basins for Path Relinking.
 */
class EliteSet {
public:
    explicit EliteSet(int capacity = 12, double minDiffRate = 0.08)
        : capacity_(std::max(1, capacity)), minDiffRate_(minDiffRate) {}

    void configure(int capacity, double minDiffRate) {
        capacity_    = std::max(1, capacity);
        minDiffRate_ = minDiffRate;
        entries_.clear();
    }

    bool tryInsert(const std::vector<int> &tour, int64_t cost, uint64_t hash);
    static int brokenPairsDistance(const std::vector<int> &a, const std::vector<int> &b);

    bool empty() const noexcept { return entries_.empty(); }
    int size() const noexcept { return static_cast<int>(entries_.size()); }
    const std::vector<EliteTour> &entries() const noexcept { return entries_; }

private:
    int capacity_        = 12;
    double minDiffRate_  = 0.08;
    std::vector<EliteTour> entries_;
};

/**
 * Granular Reactive Tabu Search + Path Relinking (GRTS-PR) solver class.
 */
class TabuSolver {
public:
    explicit TabuSolver(const Problem &prob,
                        const TabuConfig &cfg = TabuConfig{},
                        std::string logFilePath = "");

    Solution solve();

    // Helper exposed for unit testing exact move application.
    static void applyMoveToTour(std::vector<int> &tour, const TabuMove &m);
    static void fillMoveArcs(const std::vector<int> &tour, TabuMove &m);

private:
    const Problem &prob_;
    TabuConfig cfg_;
    std::string logFilePath_;
    std::mt19937 rng_;

    GranularPreprocessor prep_;
    RouteTimeWarpIndex twIndex_;
    TabuMemory mem_;
    EliteSet elite_;

    std::vector<int> tour_;
    std::vector<int> pos_;
    std::vector<int> bestFeasTour_;
    int64_t bestFeasCost_  = 0;
    bool hasFeasible_      = false;

    std::vector<int> bestInfeasTour_;
    int64_t bestMinTW_     = 0;
    int64_t bestInfeasCost_ = 0;

    double alpha_          = 10.0;
    int totalIters_        = 0;
    int bestIter_          = 0;
    double bestTimeSec_    = 0.0;
    int scanCursor_        = 0;

    // Reusable scratch buffers (avoid heap allocations inside hot loops).
    std::vector<int> stamp_;
    int stampVal_ = 0;
    std::vector<int> scratchTour_;

    void syncPositions() noexcept;
    std::vector<int> buildWindowedInsertionTour(int orderMode, bool softScore);
    void buildInitialTour(const Timer &timer);
    bool evaluateCandidateMove(TabuMove &cand,
                               int iter,
                               double currPenObj,
                               double bestAllowedScore,
                               bool hasAllowedMove) noexcept;
    TabuMove selectBestMove(int iter, int activeK, int nbFilter, const Timer &timer);
    int64_t evalMoveTimeWarpLowerBoundO1(const TabuMove &cand) const noexcept;
    bool tryEjectionChain(int iter, const Timer &timer);
    bool repairViolatedNodesExact(int iter, const Timer &timer);
    void runEscapePerturbation(int iter);
    bool runDestroyRepairKick(int iter, const Timer &timer);
    void runPathRelinking(int iter, const Timer &timer);
    void polishTourShortTabu(std::vector<int> &candidateTour, int maxSteps, const Timer &timer);
};

Solution solveTabu(const Problem &problem,
                   const TabuConfig &cfg = TabuConfig{},
                   const std::string &logFilePath = "");

#endif
