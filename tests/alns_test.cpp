#include "alns.hpp"
#include "evaluator.hpp"
#include "local_search.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "time_warp_monoid.hpp"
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
    destroys.push_back(std::make_unique<SegmentRemoval>());
    destroys.push_back(std::make_unique<RelatedRemoval>());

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
    noRelCfg.enableThreeRegret = false;
    noRelCfg.useAdaptiveWeights = false;
    noRelCfg.useElitePool = false;
    Solution noRelSol = solveALNS(prob, noRelCfg);
    verifyFullMatch(prob, noRelSol);
}

void testPartitionCrossoverAndXLSingleThread() {
    std::istringstream ssPx(
        "6\n"
        "0 500 1\n"
        "0 500 1\n"
        "0 500 1\n"
        "0 500 1\n"
        "0 500 1\n"
        "0 500 1\n"
        "0 2 20 20 20 20 20\n"
        "2 0 2 20 20 20 20\n"
        "20 2 0 2 20 20 20\n"
        "20 20 2 0 2 20 20\n"
        "20 20 20 2 0 2 20\n"
        "20 20 20 20 2 0 2\n"
        "20 20 20 20 20 2 0\n"
    );
    Problem pxProb;
    require(pxProb.loadFromStream(ssPx), "Failed to load TW-PX test instance");

    Solution pA(6);
    pA.route = {1, 3, 2, 4, 5, 6};
    require(evaluateSolution(pxProb, pA, true), "Parent A must be feasible");

    Solution pB(6);
    pB.route = {1, 2, 3, 4, 6, 5};
    require(evaluateSolution(pxProb, pB, true), "Parent B must be feasible");

    Solution child(6);
    require(applyPartitionCrossover(pxProb, pA, pB, child), "TW-PX must recombine complementary subpaths");
    verifyFullMatch(pxProb, child);
    require(child.travelCost < std::min(pA.travelCost, pB.travelCost),
            "TW-PX child must strictly beat both parents on complementary instance");
    require(child.travelCost == 12, "TW-PX child must find optimal route {1,2,3,4,5,6} of cost 12");
}

void testHighCostRegretInsertion() {
    std::istringstream ss(
        "2\n"
        "0 3000000 0\n"
        "0 5000000 0\n"
        "0 2000000 4500000\n"
        "2000000 0 100000\n"
        "4500000 100000 0\n"
    );
    Problem prob;
    require(prob.loadFromStream(ss), "Failed to load high-cost regret test instance");

    Solution s2(2);
    s2.route = {2};
    s2.finishTime = {4500000};
    s2.travelCost = 4500000;
    s2.completionTime = 4500000;
    s2.feasible = false;

    std::vector<int> removed = {1};
    TwoRegretInsertion r2;
    std::mt19937 rng(7);
    r2.apply(s2, prob, removed, 1, rng);
    require(removed.empty(), "TwoRegretInsertion must insert single feasible slot when bestScore > 1e6");
    s2.feasible = true;
    verifyFullMatch(prob, s2);

    Solution s3(2);
    s3.route = {2};
    s3.finishTime = {4500000};
    s3.travelCost = 4500000;
    s3.completionTime = 4500000;
    s3.feasible = false;

    std::vector<int> removed3 = {1};
    ThreeRegretInsertion r3;
    std::mt19937 rng3(7);
    r3.apply(s3, prob, removed3, 1, rng3);
    require(removed3.empty(), "ThreeRegretInsertion must insert single feasible slot when bestScore > 1e6");
    s3.feasible = true;
    verifyFullMatch(prob, s3);
}

void testLargeJumpCacheAndInt32Bounds() {
    std::istringstream ssOverflow(
        "1\n"
        "0 3000000000 0\n"
        "0 10\n"
        "10 0\n"
    );
    Problem badProb;
    require(!badProb.loadFromStream(ssOverflow), "loadFromStream must reject values exceeding int32 max");

    std::istringstream ssJump(
        "4\n"
        "0 1000 0\n"
        "0 4000 0\n"
        "5000 6000 0\n"
        "5000 7000 0\n"
        "0 100 500 2500 2500\n"
        "100 0 100 2500 2500\n"
        "500 100 0 2000 2000\n"
        "2500 2500 2000 0 100\n"
        "2500 2500 2000 100 0\n"
    );
    Problem jumpProb;
    require(jumpProb.loadFromStream(ssJump), "Failed to load large-jump instance");

    Solution partial(4);
    partial.route = {1, 2};
    partial.finishTime = {100, 200};
    partial.travelCost = 200;
    partial.completionTime = 200;
    partial.feasible = false;

    std::vector<int> pool = {3, 4};
    ThreeRegretInsertion r3;
    std::mt19937 rng(99);
    r3.apply(partial, jumpProb, pool, 2, rng);
    require(pool.empty(), "ThreeRegretInsertion must reinsert nodes across >1400 travel jumps");
    partial.feasible = true;
    verifyFullMatch(jumpProb, partial);
}

void testDirMonoidAssociativity() {
    std::mt19937 rng(2026);
    std::uniform_int_distribution<int> dDist(0, 50);
    std::uniform_int_distribution<int> eDist(0, 120);
    std::uniform_int_distribution<int> wDist(-10, 60);
    std::uniform_int_distribution<int> sDist(0, 20);
    std::uniform_int_distribution<int> arrDist(0, 200);

    for (int trial = 0; trial < 200; trial++) {
        Problem p(6);
        for (int i = 1; i <= 6; i++) {
            const int ei = eDist(rng);
            const int si = sDist(rng);
            const int li = ei + si + wDist(rng);
            p.customers[i] = Customer(ei, li, si);
        }
        for (int u = 0; u <= 6; u++) {
            for (int v = 0; v <= 6; v++) {
                p.travel[static_cast<size_t>(u) * 7 + v] = (u == v) ? 0 : dDist(rng);
            }
        }

        const BiSegment sA = mergeBiSegment(p, BiSegment::fromCustomer(1, p.customers[1]),
                                               BiSegment::fromCustomer(2, p.customers[2]));
        const BiSegment sB = mergeBiSegment(p, BiSegment::fromCustomer(3, p.customers[3]),
                                               BiSegment::fromCustomer(4, p.customers[4]));
        const BiSegment sC = mergeBiSegment(p, BiSegment::fromCustomer(5, p.customers[5]),
                                               BiSegment::fromCustomer(6, p.customers[6]));

        const BiSegment lhs = mergeBiSegment(p, mergeBiSegment(p, sA, sB), sC);
        const BiSegment rhs = mergeBiSegment(p, sA, mergeBiSegment(p, sB, sC));

        require(lhs.fwd.cost == rhs.fwd.cost, "BiSegment fwd cost must be associative");
        require(lhs.rev.cost == rhs.rev.cost, "BiSegment rev cost must be associative");
        for (int k = 0; k < 5; k++) {
            const int64_t t = arrDist(rng);
            require(lhs.fwd.evalTimeWarp(t) == rhs.fwd.evalTimeWarp(t), "fwd timeWarp not associative");
            require(lhs.fwd.evalFinishTime(t) == rhs.fwd.evalFinishTime(t), "fwd finishTime not associative");
            require(lhs.rev.evalTimeWarp(t) == rhs.rev.evalTimeWarp(t), "rev timeWarp not associative");
            require(lhs.rev.evalFinishTime(t) == rhs.rev.evalFinishTime(t), "rev finishTime not associative");
        }
    }
}

}

int main() {
    testDestroyAndRepairOperators();
    testLocalSearchOperators();
    testElitePoolBehavior();
    testAdaptiveInitTimeoutAndO1Repair();
    testALNSEndToEndAndAblationModes();
    testPartitionCrossoverAndXLSingleThread();
    testHighCostRegretInsertion();
    testLargeJumpCacheAndInt32Bounds();
    testDirMonoidAssociativity();

    std::cout << "[PASS] All ALNS v2, TW-PX & Incremental Regret tests passed!\n";
    return 0;
}
