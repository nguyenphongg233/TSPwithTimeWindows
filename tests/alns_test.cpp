#include "alns.hpp"
#include "evaluator.hpp"
#include "local_search.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "utils.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        std::exit(1);
    }
}

void verifyFullMatch(const Problem &prob, const Solution &sol) {
    std::vector<int64_t> expectedFinish;
    EvalResult er = evaluateRoute(prob, sol.route, true, &expectedFinish);
    require(er.feasible && sol.feasible, "Expected feasible solution");
    require(er.travelCost == sol.travelCost, "Incremental travelCost drifted from evaluateRoute");
    require(er.completionTime == sol.completionTime, "Incremental completionTime drifted from evaluateRoute");
    require(expectedFinish == sol.finishTime, "Incremental finishTime drifted from evaluateRoute");
}

void testDestroyAndRepairOperators() {
    TestGenConfig genCfg;
    genCfg.seed = 777;
    genCfg.windowSlack = 350;

    Solution baseSol(30);
    Problem prob = generateTestCase(30, genCfg, &baseSol);
    require(baseSol.feasible, "Planted base solution must be feasible");

    std::vector<std::unique_ptr<DestroyOperator>> destroys;
    destroys.push_back(std::make_unique<RandomRemoval>());
    destroys.push_back(std::make_unique<WorstRemoval>());
    destroys.push_back(std::make_unique<SegmentRemoval>());
    destroys.push_back(std::make_unique<RelatedRemoval>());
    destroys.push_back(std::make_unique<WaitingTimeRemoval>());

    std::vector<std::unique_ptr<RepairOperator>> repairs;
    repairs.push_back(std::make_unique<GreedyInsertion>());
    repairs.push_back(std::make_unique<TwoRegretInsertion>());
    repairs.push_back(std::make_unique<ThreeRegretInsertion>());

    std::mt19937 rng(12345);
    const int removeCount = 6;

    for (auto &dOp : destroys) {
        for (auto &rOp : repairs) {
            Solution cand = baseSol;
            std::vector<int> removed;

            dOp->apply(cand, prob, removed, removeCount, rng);
            require(static_cast<int>(removed.size()) == removeCount, "Destroy operator removed wrong count");
            require(static_cast<int>(cand.route.size()) == prob.n - removeCount, "Remaining route size mismatch");

            std::vector<int> combined = cand.route;
            combined.insert(combined.end(), removed.begin(), removed.end());
            require(isValidPermutation(prob, combined), "Destroy lost or duplicated customer IDs");

            rOp->apply(cand, prob, removed, removeCount, rng);
            std::vector<int> afterRepair = cand.route;
            afterRepair.insert(afterRepair.end(), removed.begin(), removed.end());
            require(isValidPermutation(prob, afterRepair), "Repair lost or duplicated customer IDs");

            if (removed.empty()) {
                cand.feasible = true;
                verifyFullMatch(prob, cand);
            }
        }
    }
}

void testLocalSearchOperators() {
    std::istringstream ss(
        "4\n"
        "0 200 1\n"
        "0 200 1\n"
        "0 200 1\n"
        "0 200 1\n"
        "0 2 20 20 20\n"
        "2 0 3 18 25\n"
        "20 3 0 4 22\n"
        "20 18 4 0 3\n"
        "20 25 22 3 0\n"
    );
    Problem prob;
    require(prob.loadFromStream(ss), "Failed to load N=4 local search instance");

    Solution crossed(prob.n);
    crossed.route = {1, 3, 2, 4};
    require(evaluateSolution(prob, crossed), "Initial crossed route must be feasible");
    const int64_t initialCrossedCost = crossed.travelCost;

    Timer timer;
    std::mt19937 rng(42);
    LocalSearchEngine engine(prob);

    Solution s2opt = crossed;
    require(engine.twoOpt(s2opt, rng, timer, 1.0), "twoOpt should uncross {1, 3, 2, 4} -> {1, 2, 3, 4}");
    require(s2opt.travelCost < initialCrossedCost, "twoOpt must strictly reduce travelCost");
    require(s2opt.travelCost == 12, "Optimal uncrossed open route {1, 2, 3, 4} must have cost 12");
    verifyFullMatch(prob, s2opt);

    Solution sReloc = crossed;
    require(engine.relocate(sReloc, rng, timer, 1.0), "relocate should improve suboptimal tour");
    require(sReloc.travelCost < initialCrossedCost, "relocate must reduce travelCost");
    verifyFullMatch(prob, sReloc);

    Solution sSwap(prob.n);
    sSwap.route = {4, 2, 3, 1};
    require(evaluateSolution(prob, sSwap), "Initial swap route must be feasible");
    const int64_t beforeSwap = sSwap.travelCost;
    require(engine.swapMoves(sSwap, rng, timer, 1.0), "swapMoves should swap endpoints 4 and 1");
    require(sSwap.travelCost < beforeSwap, "swapMoves must reduce travelCost");
    verifyFullMatch(prob, sSwap);

    std::istringstream ssOrOpt(
        "5\n"
        "0 300 1\n"
        "0 300 1\n"
        "10 300 1\n"
        "0 300 1\n"
        "0 300 1\n"
        "0 2 30 30 30 30\n"
        "2 0 30 30 2 30\n"
        "30 30 0 2 30 30\n"
        "30 30 30 0 30 2\n"
        "30 30 2 30 0 30\n"
        "30 30 30 30 30 0\n"
    );
    Problem probOrOpt;
    require(probOrOpt.loadFromStream(ssOrOpt), "Failed to load N=5 Or-opt instance");
    Solution sOrOpt(probOrOpt.n);
    sOrOpt.route = {1, 2, 3, 4, 5};
    require(evaluateSolution(probOrOpt, sOrOpt), "Initial Or-opt route must be feasible");
    const int64_t beforeOrOpt = sOrOpt.travelCost;
    LocalSearchEngine orEngine(probOrOpt);
    require(orEngine.orOpt(sOrOpt, rng, timer, 1.0), "orOpt should relocate block {2, 3} after node 4");
    require(sOrOpt.travelCost < beforeOrOpt, "orOpt must strictly reduce travelCost");
    verifyFullMatch(probOrOpt, sOrOpt);

    TestGenConfig genCfg;
    genCfg.seed = 909;
    genCfg.windowSlack = 500;
    Solution synthSol(60);
    Problem synthProb = generateTestCase(60, genCfg, &synthSol);
    LocalSearchEngine synthEngine(synthProb);
    for (int u = 1; u <= synthProb.n; u++) {
        require(synthEngine.tightenedEarliest(u) >= synthProb.customers[u].e, "Tightened e_u must not decrease");
        require(synthEngine.tightenedLatest(u) <= synthProb.customers[u].l, "Tightened l_u must not increase");
        require(synthEngine.tightenedEarliest(u) + synthProb.customers[u].s <= synthEngine.tightenedLatest(u),
                "Tightened window must keep planted feasible instance valid");
    }
    const int64_t beforeVND = synthSol.travelCost;
    improveWithLocalSearch(synthProb, synthSol, 42, 0.5);
    require(synthSol.travelCost <= beforeVND, "VND must never worsen travelCost");
    verifyFullMatch(synthProb, synthSol);

    TestGenConfig bigCfg;
    bigCfg.seed = 1337;
    bigCfg.windowSlack = 600;
    Solution bigSol(340);
    Problem bigProb = generateTestCase(340, bigCfg, &bigSol);
    const int64_t beforeBigVND = bigSol.travelCost;
    improveWithLocalSearch(bigProb, bigSol, 42, 0.4);
    require(bigSol.travelCost <= beforeBigVND, "Candidate-filtered N=340 VND must never worsen travelCost");
    verifyFullMatch(bigProb, bigSol);
}

void testElitePoolBehavior() {
    TestGenConfig genCfg;
    genCfg.seed = 314;
    genCfg.windowSlack = 800;

    Solution baseSol(15);
    Problem prob = generateTestCase(15, genCfg, &baseSol);

    ElitePool pool(5);
    require(pool.empty() && pool.capacity() == 5, "ElitePool initial state invalid");

    Solution infeas(15);
    infeas.feasible = false;
    require(!pool.tryInsert(infeas), "ElitePool must reject infeasible solutions");

    require(pool.tryInsert(baseSol), "First feasible solution must enter ElitePool");
    require(!pool.tryInsert(baseSol), "Duplicate route must be rejected by ElitePool");
    require(pool.size() == 1, "ElitePool size should remain 1 after duplicate");

    std::mt19937 rng(99);
    int insertedCount = 1;
    Solution cur = baseSol;
    for (int step = 0; step < 40 && insertedCount < 8; step++) {
        int i = static_cast<int>(rng() % prob.n);
        int j = static_cast<int>(rng() % prob.n);
        if (i == j) continue;
        Solution cand = cur;
        std::swap(cand.route[i], cand.route[j]);
        if (evaluateSolution(prob, cand)) {
            if (pool.tryInsert(cand)) {
                insertedCount++;
            }
            cur = cand;
        }
    }

    require(pool.size() <= 5, "ElitePool exceeded capacity");
    const auto &entries = pool.entries();
    for (size_t k = 0; k + 1 < entries.size(); k++) {
        const bool orderedDesc = (entries[k].travelCost > entries[k + 1].travelCost) ||
                                 (entries[k].travelCost == entries[k + 1].travelCost &&
                                  entries[k].completionTime >= entries[k + 1].completionTime);
        require(orderedDesc, "ElitePool must stay sorted in descending cost order (worst to best)");
    }

    for (int s = 0; s < 10; s++) {
        const Solution &picked = pool.sample(rng);
        require(picked.feasible, "Sampled ElitePool entry must be feasible");
    }

    EliteEdgeRemoval edgeOp(&pool);
    Solution probe = entries.front();
    std::vector<int> edgeRemoved;
    edgeOp.apply(probe, prob, edgeRemoved, 4, rng);
    require(static_cast<int>(edgeRemoved.size()) == 4, "EliteEdgeRemoval must remove requested count");
    std::vector<int> merged = probe.route;
    merged.insert(merged.end(), edgeRemoved.begin(), edgeRemoved.end());
    require(isValidPermutation(prob, merged), "EliteEdgeRemoval must preserve customer permutation");

    TwoRegretInsertion regretOp;
    regretOp.apply(probe, prob, edgeRemoved, 4, rng);
    if (edgeRemoved.empty()) {
        probe.feasible = true;
        verifyFullMatch(prob, probe);
    }
}

void testAdaptiveInitTimeoutAndO1Repair() {
    TestGenConfig genCfg;
    genCfg.seed = 5150;
    genCfg.windowSlack = 180;

    Solution planted(80);
    Problem prob = generateTestCase(80, genCfg, &planted);
    require(planted.feasible, "Planted N=80 solution must be feasible");

    std::mt19937 rng(77);
    GreedyInsertion greedyOp;
    TwoRegretInsertion regretOp;
    RandomRemoval randRem;

    for (int trial = 0; trial < 20; trial++) {
        Solution s = planted;
        std::vector<int> rem;
        randRem.apply(s, prob, rem, 15, rng);
        if (trial % 2 == 0) {
            greedyOp.apply(s, prob, rem, 15, rng);
        } else {
            regretOp.apply(s, prob, rem, 15, rng);
        }
        if (rem.empty()) {
            s.feasible = true;
            verifyFullMatch(prob, s);
        }
    }
}

void testALNSEndToEndAndAblationModes() {
    TestGenConfig genCfg;
    genCfg.seed = 2026;
    genCfg.windowSlack = 250;

    Solution planted(40);
    Problem prob = generateTestCase(40, genCfg, &planted);
    require(planted.feasible, "Planted N=40 solution must be feasible");

    SolverConfig fullCfg;
    fullCfg.seed = 42;
    fullCfg.timeLimitSec = 0.25;
    Solution fullSol = solveALNS(prob, fullCfg);
    verifyFullMatch(prob, fullSol);
    require(fullSol.travelCost <= planted.travelCost, "Full ALNS should match or beat planted cost");

    SolverConfig noLsCfg = fullCfg;
    noLsCfg.useLocalSearch = false;
    Solution noLsSol = solveALNS(prob, noLsCfg);
    verifyFullMatch(prob, noLsSol);

    SolverConfig noRelCfg = fullCfg;
    noRelCfg.enableRelatedRemoval = false;
    noRelCfg.enableEliteEdgeRemoval = false;
    noRelCfg.enableWaitingRemoval = false;
    noRelCfg.enableThreeRegret = false;
    noRelCfg.useAdaptiveWeights = false;
    noRelCfg.useElitePool = false;
    Solution noRelSol = solveALNS(prob, noRelCfg);
    verifyFullMatch(prob, noRelSol);
}

void testHighCostRegretInsertionAndSmallN() {
    // High-cost instance where best insertion score > 1,000,000 and only 1 feasible position exists
    std::istringstream ss(
        "2\n"
        "0 2000000 1\n"
        "2500000 5000000 1\n"
        "0 1500000 3000000\n"
        "1500000 0 1500000\n"
        "3000000 1500000 0\n"
    );
    Problem prob;
    require(prob.loadFromStream(ss), "Failed to load high-cost N=2 instance");

    std::mt19937 rng(7);
    for (int opType = 0; opType < 2; opType++) {
        Solution sol(prob.n);
        sol.route = {1};
        sol.finishTime = {1500001};
        sol.travelCost = 1500000;
        std::vector<int> removed = {2};
        if (opType == 0) {
            TwoRegretInsertion op;
            op.apply(sol, prob, removed, 1, rng);
        } else {
            ThreeRegretInsertion op;
            op.apply(sol, prob, removed, 1, rng);
        }
        require(removed.empty(), "Regret insertion must insert feasible high-cost customer");
        sol.feasible = true;
        verifyFullMatch(prob, sol);
    }

    // N = 1 ALNS should return immediately without spinning for timeLimitSec
    std::istringstream ss1(
        "1\n"
        "0 100 5\n"
        "0 10\n"
        "10 0\n"
    );
    Problem p1;
    require(p1.loadFromStream(ss1), "Failed to load N=1 instance");
    SolverConfig cfg1;
    cfg1.timeLimitSec = 5.0;
    Timer t;
    Solution s1 = solveALNS(p1, cfg1);
    require(t.elapsedSeconds() < 0.5, "ALNS should exit immediately for N <= 1");
    verifyFullMatch(p1, s1);
}

}

int main() {
    testDestroyAndRepairOperators();
    testLocalSearchOperators();
    testElitePoolBehavior();
    testAdaptiveInitTimeoutAndO1Repair();
    testALNSEndToEndAndAblationModes();
    testHighCostRegretInsertionAndSmallN();

    std::cout << "[PASS] All ALNS, LocalSearch & ElitePool unit tests passed successfully!\n";
    return 0;
}
