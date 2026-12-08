#include "evaluator.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "tabu_search.hpp"
#include "utils.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <numeric>
#include <random>
#include <vector>

namespace {

Problem makeAsymmetricTestProblem(int n, uint32_t seed) {
    TestGenConfig gcfg;
    gcfg.seed = seed;
    gcfg.windowSlack = 150;
    Problem prob = generateTestCase(n, gcfg);

    // Inject intentional asymmetry t(u,v) != t(v,u) while keeping problem well-formed
    std::mt19937 rng(seed + 999);
    std::uniform_int_distribution<int> jitter(0, 35);
    for (int u = 0; u <= n; ++u) {
        for (int v = 1; v <= n; ++v) {
            if (u == v) continue;
            prob.travel[static_cast<size_t>(u) * (n + 1) + v] += jitter(rng);
        }
    }
    return prob;
}

bool sameSummary(const SegmentSummary &a, const SegmentSummary &b) {
    return a.first == b.first &&
           a.last == b.last &&
           a.cost == b.cost &&
           a.duration == b.duration &&
           a.timeWarp == b.timeWarp &&
           a.earliest == b.earliest &&
           a.latest == b.latest;
}

void testTimeWarpAssociativity() {
    Problem prob = makeAsymmetricTestProblem(15, 101);
    std::mt19937 rng(202);
    std::vector<int> perm(prob.n);
    std::iota(perm.begin(), perm.end(), 1);

    for (int trial = 0; trial < 200; ++trial) {
        std::shuffle(perm.begin(), perm.end(), rng);
        int cut1 = 1 + static_cast<int>(rng() % 5);
        int cut2 = cut1 + 1 + static_cast<int>(rng() % 5);

        auto buildRange = [&](int l, int r) {
            SegmentSummary s = SegmentSummary::fromNode(l == 0 ? 0 : perm[l - 1], prob);
            for (int k = l + 1; k <= r; ++k) {
                s = concatSegments(s, SegmentSummary::fromNode(perm[k - 1], prob), prob);
            }
            return s;
        };

        SegmentSummary A = buildRange(0, cut1);
        SegmentSummary B = buildRange(cut1 + 1, cut2);
        SegmentSummary C = buildRange(cut2 + 1, prob.n);

        SegmentSummary leftAssoc  = concatSegments(concatSegments(A, B, prob), C, prob);
        SegmentSummary rightAssoc = concatSegments(A, concatSegments(B, C, prob), prob);
        assert(sameSummary(leftAssoc, rightAssoc));
    }
    std::cout << "[PASS] testTimeWarpAssociativity\n";
}

void testTimeWarpEquivalenceWithEvaluator() {
    TestGenConfig gcfg;
    gcfg.seed = 303;
    gcfg.windowSlack = 180;
    Solution planted;
    Problem prob = generateTestCase(25, gcfg, &planted);

    std::mt19937 rng(404);
    std::vector<int> tour(prob.n + 1, 0);

    // 1. Check planted feasible tour
    for (int k = 1; k <= prob.n; ++k) tour[k] = planted.route[k - 1];
    SegmentSummary ps = evaluateTourTimeWarpLinear(tour, prob);
    EvalResult pe = evaluateRoute(prob, planted.route, true);
    assert(pe.feasible);
    assert(ps.timeWarp == 0);
    assert(ps.cost == pe.travelCost);

    // 2. Check 300 random permutations (mix of feasible and infeasible)
    std::vector<int> route(prob.n);
    std::iota(route.begin(), route.end(), 1);
    for (int trial = 0; trial < 300; ++trial) {
        if (trial < 150) {
            // Small perturbation of planted route to get many feasible & near-feasible routes
            route = planted.route;
            int swaps = 1 + static_cast<int>(rng() % 3);
            for (int s = 0; s < swaps; ++s) {
                int a = static_cast<int>(rng() % static_cast<uint32_t>(prob.n));
                int b = static_cast<int>(rng() % static_cast<uint32_t>(prob.n));
                std::swap(route[a], route[b]);
            }
        } else {
            std::shuffle(route.begin(), route.end(), rng);
        }
        for (int k = 1; k <= prob.n; ++k) tour[k] = route[k - 1];

        SegmentSummary s = evaluateTourTimeWarpLinear(tour, prob);
        EvalResult e = evaluateRoute(prob, route, true);
        assert((s.timeWarp == 0) == e.feasible);
        int64_t directCost = 0;
        for (int k = 1; k <= prob.n; ++k) {
            directCost += prob.getTravel(tour[k - 1], tour[k]);
        }
        assert(s.cost == directCost);
        if (e.feasible) {
            assert(s.cost == e.travelCost);
        }
    }
    std::cout << "[PASS] testTimeWarpEquivalenceWithEvaluator\n";
}

void testAll4NeighborhoodEvaluationsExact() {
    const int n = 35;
    Problem prob = makeAsymmetricTestProblem(n, 505);
    std::mt19937 rng(606);

    std::vector<int> tour(n + 1, 0);
    std::iota(tour.begin() + 1, tour.end(), 1);
    std::shuffle(tour.begin() + 1, tour.end(), rng);

    RouteTimeWarpIndex idx;
    idx.build(tour, prob);

    // Verify full summary
    assert(sameSummary(idx.fullSummary(), evaluateTourTimeWarpLinear(tour, prob)));

    // 1. Relocate (300 random pairs)
    for (int t = 0; t < 300; ++t) {
        int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n));
        int j = static_cast<int>(rng() % static_cast<uint32_t>(n + 1));
        if (j == i || j == i - 1) continue;

        SegmentSummary fast = idx.evalRelocate(i, j, prob);
        int64_t fastCostO1 = idx.evalRelocateCostO1(tour, i, j, prob);
        std::vector<int> copy = tour;
        TabuMove m;
        m.type = TabuMoveType::Relocate;
        m.i = i;
        m.j = j;
        TabuSolver::applyMoveToTour(copy, m);
        SegmentSummary exact = evaluateTourTimeWarpLinear(copy, prob);
        assert(sameSummary(fast, exact));
        assert(fastCostO1 == exact.cost);
    }

    // 2. Or-opt (len 2 and 3, 300 random pairs)
    for (int len : {2, 3}) {
        for (int t = 0; t < 150; ++t) {
            int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - len + 1));
            int j = static_cast<int>(rng() % static_cast<uint32_t>(n + 1));
            if (j >= i - 1 && j <= i + len - 1) continue;

            SegmentSummary fast = idx.evalOrOpt(i, len, j, prob);
            int64_t fastCostO1 = idx.evalOrOptCostO1(tour, i, len, j, prob);
            std::vector<int> copy = tour;
            TabuMove m;
            m.type = (len == 2) ? TabuMoveType::OrOpt2 : TabuMoveType::OrOpt3;
            m.i = i;
            m.j = j;
            TabuSolver::applyMoveToTour(copy, m);
            SegmentSummary exact = evaluateTourTimeWarpLinear(copy, prob);
            assert(sameSummary(fast, exact));
            assert(fastCostO1 == exact.cost);
        }
    }

    // 2b. Reversed Or-opt (len 2 and 3, 300 random pairs on asymmetric matrix)
    for (int len : {2, 3}) {
        for (int t = 0; t < 150; ++t) {
            int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - len + 1));
            int j = static_cast<int>(rng() % static_cast<uint32_t>(n + 1));
            if (j >= i - 1 && j <= i + len - 1) continue;

            SegmentSummary fast = idx.evalRevOrOpt(i, len, j, prob);
            int64_t fastCostO1 = idx.evalRevOrOptCostO1(tour, i, len, j, prob);
            std::vector<int> copy = tour;
            TabuMove m;
            m.type = (len == 2) ? TabuMoveType::RevOrOpt2 : TabuMoveType::RevOrOpt3;
            m.i = i;
            m.j = j;
            TabuSolver::applyMoveToTour(copy, m);
            SegmentSummary exact = evaluateTourTimeWarpLinear(copy, prob);
            assert(sameSummary(fast, exact));
            assert(fastCostO1 == exact.cost);
        }
    }

    // 3. Swap (200 random pairs)
    for (int t = 0; t < 200; ++t) {
        int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - 1));
        int j = i + 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - i));

        SegmentSummary fast = idx.evalSwap(i, j, prob);
        int64_t fastCostO1 = idx.evalSwapCostO1(tour, i, j, prob);
        std::vector<int> copy = tour;
        TabuMove m;
        m.type = TabuMoveType::Swap;
        m.i = i;
        m.j = j;
        TabuSolver::applyMoveToTour(copy, m);
        SegmentSummary exact = evaluateTourTimeWarpLinear(copy, prob);
        assert(sameSummary(fast, exact));
        assert(fastCostO1 == exact.cost);
    }

    // 4. Asymmetric 2-opt (300 random intervals)
    for (int t = 0; t < 300; ++t) {
        int l = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - 1));
        int r = l + 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - l));

        SegmentSummary fast = idx.evalTwoOpt(l, r, prob);
        int64_t fastCostO1 = idx.evalTwoOptCostO1(tour, l, r, prob);
        std::vector<int> copy = tour;
        TabuMove m;
        m.type = TabuMoveType::TwoOpt;
        m.i = l;
        m.j = r;
        TabuSolver::applyMoveToTour(copy, m);
        SegmentSummary exact = evaluateTourTimeWarpLinear(copy, prob);
        assert(sameSummary(fast, exact));
        assert(fastCostO1 == exact.cost);
    }

    std::cout << "[PASS] testAll4NeighborhoodEvaluationsExact\n";
}

void testZobristHashIncremental() {
    const int n = 25;
    TabuMemory mem;
    mem.init(n, 777, 7, 25);

    std::mt19937 rng(888);
    std::vector<int> tour(n + 1, 0);
    std::iota(tour.begin() + 1, tour.end(), 1);
    std::shuffle(tour.begin() + 1, tour.end(), rng);

    uint64_t h = mem.computeTourHash(tour);

    // Check Relocate, OrOpt2, OrOpt3, Swap delta hash equivalence
    for (int step = 0; step < 200; ++step) {
        int kind = step % 4;
        TabuMove m;
        if (kind == 0) {
            int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n));
            int j = static_cast<int>(rng() % static_cast<uint32_t>(n + 1));
            if (j == i || j == i - 1) continue;
            m.type = TabuMoveType::Relocate;
            m.i = i;
            m.j = j;
        } else if (kind == 1) {
            int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - 1));
            int j = static_cast<int>(rng() % static_cast<uint32_t>(n + 1));
            if (j >= i - 1 && j <= i + 1) continue;
            m.type = TabuMoveType::OrOpt2;
            m.i = i;
            m.j = j;
        } else if (kind == 2) {
            int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - 2));
            int j = static_cast<int>(rng() % static_cast<uint32_t>(n + 1));
            if (j >= i - 1 && j <= i + 2) continue;
            m.type = TabuMoveType::OrOpt3;
            m.i = i;
            m.j = j;
        } else {
            int i = 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - 1));
            int j = i + 1 + static_cast<int>(rng() % static_cast<uint32_t>(n - i));
            m.type = TabuMoveType::Swap;
            m.i = i;
            m.j = j;
        }

        TabuSolver::fillMoveArcs(tour, m);
        uint64_t nextH = mem.computeDeltaHash(h, m.removed, m.numRemoved, m.added, m.numAdded);
        TabuSolver::applyMoveToTour(tour, m);
        uint64_t exactH = mem.computeTourHash(tour);
        assert(nextH == exactH);
        h = exactH;
    }

    std::cout << "[PASS] testZobristHashIncremental\n";
}

void testGranularTighteningPreservesPlantedTour() {
    for (int slack : {60, 250, 1500}) {
        TestGenConfig gcfg;
        gcfg.seed = static_cast<uint32_t>(1000 + slack);
        gcfg.windowSlack = slack;
        Solution planted;
        Problem prob = generateTestCase(40, gcfg, &planted);

        GranularPreprocessor prep;
        prep.build(prob, 40);

        int prev = 0;
        for (int u : planted.route) {
            assert(prep.isCompatible(prev, u));
            prev = u;
        }
    }
    std::cout << "[PASS] testGranularTighteningPreservesPlantedTour\n";
}

void testEndToEndSolverAndPresets() {
    TestGenConfig gcfg;
    gcfg.seed = 2026;
    gcfg.windowSlack = 250;
    Solution planted;
    Problem prob = generateTestCase(30, gcfg, &planted);

    std::vector<TabuConfig> presets = {
        TabuConfig::presetV1(42, 0.25),
        TabuConfig::presetV2(42, 0.25),
        TabuConfig::presetV3(42, 0.25),
        TabuConfig::presetV4(42, 0.25),
        TabuConfig::presetV5(42, 0.25),
        TabuConfig::presetV6(42, 0.25)
    };
    TabuConfig rrCfg = TabuConfig::presetV6(42, 0.25);
    rrCfg.moveStrategy = MoveStrategy::RoundRobin;
    presets.push_back(rrCfg);

    for (size_t idx = 0; idx < presets.size(); ++idx) {
        Solution sol = solveTabu(prob, presets[idx]);
        assert(sol.feasible);
        EvalResult check = evaluateRoute(prob, sol.route, true);
        assert(check.feasible);
        assert(check.travelCost == sol.travelCost);
        assert(sol.travelCost <= planted.travelCost);
    }

    std::cout << "[PASS] testEndToEndSolverAndPresets\n";
}

} // namespace

int main() {
    testTimeWarpAssociativity();
    testTimeWarpEquivalenceWithEvaluator();
    testAll4NeighborhoodEvaluationsExact();
    testZobristHashIncremental();
    testGranularTighteningPreservesPlantedTour();
    testEndToEndSolverAndPresets();
    std::cout << "All 6 Tabu Search (GRTS-PR) unit tests passed!\n";
    return 0;
}
