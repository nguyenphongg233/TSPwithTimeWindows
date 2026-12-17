#include "evaluator.hpp"
#include "exact_search.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "utils.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <numeric>
#include <sstream>
#include <vector>

namespace {

// Brute-force exact reference for tiny N <= 8
int64_t bruteForceOptimal(const Problem &prob, bool &outFound) {
    std::vector<int> perm(prob.n);
    std::iota(perm.begin(), perm.end(), 1);
    int64_t best = 1e18;
    outFound = false;
    do {
        EvalResult res = evaluateRoute(prob, perm, false);
        if (res.feasible) {
            outFound = true;
            if (res.travelCost < best) best = res.travelCost;
        }
    } while (std::next_permutation(perm.begin(), perm.end()));
    return best;
}

// 1. Test the exact example from the problem slides (N = 5)
void testSlideExampleN5() {
    std::istringstream ss(
        "5\n"
        "50 90 20\n"
        "300 350 15\n"
        "215 235 5\n"
        "374 404 20\n"
        "107 147 20\n"
        "0 50 10 100 70 10\n"
        "50 0 40 70 20 40\n"
        "10 40 0 80 60 0\n"
        "100 70 80 0 70 80\n"
        "70 20 60 70 0 60\n"
        "10 40 0 80 60 0\n"
    );
    Problem p;
    assert(p.loadFromStream(ss));

    bool bfFound = false;
    int64_t bfOpt = bruteForceOptimal(p, bfFound);
    assert(bfFound);

    ExactSearchConfig cfg;
    cfg.timeLimitSec = 5.0;
    cfg.useWarmStart = false;

    ExactSearchStats stBnb, stDp, stAstar, stBeam;
    Solution sBnb   = solveBranchAndBound(p, cfg, &stBnb);
    Solution sDp    = solveDominanceDP(p, cfg, &stDp);
    Solution sAstar = solveAStar(p, cfg, &stAstar);
    Solution sBeam  = solveBeamSearch(p, cfg, &stBeam);

    assert(sBnb.feasible && stBnb.optimal && sBnb.travelCost == bfOpt);
    assert(sDp.feasible && stDp.optimal && sDp.travelCost == bfOpt);
    assert(sAstar.feasible && stAstar.optimal && sAstar.travelCost == bfOpt);
    assert(sBeam.feasible && sBeam.travelCost == bfOpt);
}

// 2. Test asymmetric travel matrix where Pareto trade-off (cost vs time) matters
void testAsymmetricParetoTradeoff() {
    std::istringstream ss(
        "4\n"
        "0 30 5\n"
        "0 30 5\n"
        "10 40 5\n"
        "35 50 5\n"
        "0 5 12 20 30\n"
        "15 0 25 4 30\n"
        "10 2 0 18 5\n"
        "20 6 3 0 8\n"
        "30 15 12 9 0\n"
    );
    Problem p;
    assert(p.loadFromStream(ss));

    bool bfFound = false;
    int64_t bfOpt = bruteForceOptimal(p, bfFound);
    assert(bfFound);

    ExactSearchConfig cfg;
    cfg.timeLimitSec = 5.0;
    cfg.useWarmStart = false;

    ExactSearchStats stBnb, stDp, stAstar;
    Solution sBnb   = solveBranchAndBound(p, cfg, &stBnb);
    Solution sDp    = solveDominanceDP(p, cfg, &stDp);
    Solution sAstar = solveAStar(p, cfg, &stAstar);
    Solution sBeam  = solveBeamSearch(p, cfg);

    assert(sBnb.feasible && stBnb.optimal && sBnb.travelCost == bfOpt);
    assert(sDp.feasible && stDp.optimal && sDp.travelCost == bfOpt);
    assert(sAstar.feasible && stAstar.optimal && sAstar.travelCost == bfOpt);
    assert(sBeam.feasible && sBeam.travelCost >= bfOpt);
}

// 3. Test infeasible instance: all exact solvers must prove infeasibility
void testInfeasibleInstance() {
    std::istringstream ss(
        "3\n"
        "0 10 5\n"
        "0 10 5\n"
        "0 10 5\n"
        "0 8 8 8\n"
        "8 0 8 8\n"
        "8 8 0 8\n"
        "8 8 8 0\n"
    );
    Problem p;
    assert(p.loadFromStream(ss));

    ExactSearchConfig cfg;
    cfg.timeLimitSec = 2.0;

    ExactSearchStats stBnb, stDp, stAstar;
    Solution sBnb   = solveBranchAndBound(p, cfg, &stBnb);
    Solution sDp    = solveDominanceDP(p, cfg, &stDp);
    Solution sAstar = solveAStar(p, cfg, &stAstar);
    Solution sBeam  = solveBeamSearch(p, cfg);

    assert(!sBnb.feasible && stBnb.optimal);
    assert(!sDp.feasible && stDp.optimal);
    assert(!sAstar.feasible && stAstar.optimal);
    assert(!sBeam.feasible);
}

// 4. Cross-validate BnB == DP == A* == BruteForce on synthetic N = 8 instances
void testCrossValidationN8() {
    for (uint32_t seed = 1; seed <= 5; ++seed) {
        TestGenConfig gcfg;
        gcfg.seed = 100 + seed;
        gcfg.windowSlack = 120;
        Problem p = generateTestCase(8, gcfg);

        bool bfFound = false;
        int64_t bfOpt = bruteForceOptimal(p, bfFound);
        assert(bfFound);

        ExactSearchConfig cfg;
        cfg.timeLimitSec = 5.0;
        cfg.useWarmStart = true;

        ExactSearchStats stBnb, stDp, stAstar;
        Solution sBnb   = solveBranchAndBound(p, cfg, &stBnb);
        Solution sDp    = solveDominanceDP(p, cfg, &stDp);
        Solution sAstar = solveAStar(p, cfg, &stAstar);
        Solution sBeam  = solveBeamSearch(p, cfg);

        assert(sBnb.feasible && stBnb.optimal && sBnb.travelCost == bfOpt);
        assert(sDp.feasible && stDp.optimal && sDp.travelCost == bfOpt);
        assert(sAstar.feasible && stAstar.optimal && sAstar.travelCost == bfOpt);
        assert(sBeam.feasible && evaluateSolution(p, sBeam, true));
        assert(sBeam.travelCost >= bfOpt);
    }
}

// 5. Cross-validate BnB == DP == A* on N = 12 synthetic instance
void testCrossValidationN12() {
    TestGenConfig gcfg;
    gcfg.seed = 2026;
    gcfg.windowSlack = 150;
    Problem p = generateTestCase(12, gcfg);

    ExactSearchConfig cfg;
    cfg.timeLimitSec = 5.0;
    cfg.useWarmStart = true;

    ExactSearchStats stBnb, stDp, stAstar;
    Solution sBnb   = solveBranchAndBound(p, cfg, &stBnb);
    Solution sDp    = solveDominanceDP(p, cfg, &stDp);
    Solution sAstar = solveAStar(p, cfg, &stAstar);
    Solution sBeam  = solveBeamSearch(p, cfg);

    assert(sBnb.feasible && stBnb.optimal);
    assert(sDp.feasible && stDp.optimal);
    assert(sAstar.feasible && stAstar.optimal);
    assert(sBnb.travelCost == sDp.travelCost);
    assert(sDp.travelCost == sAstar.travelCost);
    assert(sBeam.feasible && evaluateSolution(p, sBeam, true));
    assert(sBeam.travelCost >= sBnb.travelCost);
}

// 6. Test Beam Search scalability on N = 50 and N = 200
void testBeamSearchLargeScale() {
    for (int n : {50, 200}) {
        TestGenConfig gcfg;
        gcfg.seed = 42 + static_cast<uint32_t>(n);
        gcfg.windowSlack = 200;
        Problem p = generateTestCase(n, gcfg);

        ExactSearchConfig cfg;
        cfg.timeLimitSec = 5.0;
        cfg.beamWidth = 64;
        ExactSearchStats st;
        Solution sol = solveBeamSearch(p, cfg, &st);
        assert(sol.feasible);
        assert(evaluateSolution(p, sol, true));
    }
}

} // namespace

int main() {
    testSlideExampleN5();
    testAsymmetricParetoTradeoff();
    testInfeasibleInstance();
    testCrossValidationN8();
    testCrossValidationN12();
    testBeamSearchLargeScale();

    std::cout << "[PASS] All 6 Exact & Bridge Search (BnB, Dominance DP, A*, Beam) tests passed!\n";
    return 0;
}
