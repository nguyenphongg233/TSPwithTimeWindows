#include "evaluator.hpp"
#include "heuristic.hpp"
#include "problem.hpp"
#include "solution.hpp"
#include "utils.hpp"
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <vector>

namespace {

void require(bool condition, const char *message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        std::exit(1);
    }
}

void verifyConsistentEvaluation(const Problem &prob, const Solution &sol) {
    std::vector<int64_t> expectedFinish;
    EvalResult er = evaluateRoute(prob, sol.route, true, &expectedFinish);
    require(er.feasible == sol.feasible, "Solution feasibility flag mismatch with evaluateRoute");
    if (sol.feasible) {
        require(er.travelCost == sol.travelCost, "Solution travelCost mismatch with evaluateRoute");
        require(er.completionTime == sol.completionTime, "Solution completionTime mismatch with evaluateRoute");
        require(expectedFinish == sol.finishTime, "Solution finishTime vector mismatch with evaluateRoute");
    }
}

void testSingleCustomerConstructive() {
    std::istringstream ss(
        "1\n"
        "10 25 5\n"
        "0 6\n"
        "50 0\n"
    );
    Problem prob;
    require(prob.loadFromStream(ss), "Failed to load N=1 instance");

    Solution s1 = nearestFeasibleNeighbor(prob, 0);
    require(s1.feasible, "nearestFeasibleNeighbor failed on feasible N=1");
    require(s1.route == std::vector<int>{1}, "Unexpected route on N=1");
    require(s1.travelCost == 6, "Unexpected travelCost on N=1");
    require(s1.completionTime == 15, "Unexpected completionTime on N=1");
    verifyConsistentEvaluation(prob, s1);

    Solution s2 = greedyInsertion(prob, 0);
    require(s2.feasible && s2.travelCost == 6 && s2.completionTime == 15, "greedyInsertion failed on N=1");
    verifyConsistentEvaluation(prob, s2);

    Solution s3 = buildInitialSolution(prob, 42);
    require(s3.feasible && s3.travelCost == 6 && s3.completionTime == 15, "buildInitialSolution failed on N=1");
    verifyConsistentEvaluation(prob, s3);
}

void testLookaheadAvoidsGreedyTrap() {
    std::istringstream ss(
        "3\n"
        "0 100 2\n"
        "0 12 2\n"
        "0 40 2\n"
        "0 2 9 15\n"
        "2 0 12 10\n"
        "9 12 0 5\n"
        "15 10 5 0\n"
    );
    Problem prob;
    require(prob.loadFromStream(ss), "Failed to load N=3 trap instance");

    Solution nfn = nearestFeasibleNeighbor(prob, 0);
    require(nfn.feasible, "Lookahead nearestFeasibleNeighbor should avoid greedy trap");
    require(nfn.route[0] == 2, "Customer 2 must be visited first to meet tight deadline l_2=12");
    verifyConsistentEvaluation(prob, nfn);

    Solution initSol = buildInitialSolution(prob, 99);
    require(initSol.feasible, "buildInitialSolution should solve N=3 trap instance");
    verifyConsistentEvaluation(prob, initSol);
}

void testInfeasibleInstanceDetection() {
    std::istringstream ss(
        "2\n"
        "0 8 5\n"
        "0 8 5\n"
        "0 4 4\n"
        "4 0 5\n"
        "4 5 0\n"
    );
    Problem prob;
    require(prob.loadFromStream(ss), "Failed to load infeasible N=2 instance");

    Solution s1 = nearestFeasibleNeighbor(prob, 0);
    require(!s1.feasible, "nearestFeasibleNeighbor must report infeasible on impossible instance");

    Solution s2 = greedyInsertion(prob, 0);
    require(!s2.feasible, "greedyInsertion must report infeasible on impossible instance");
}

void testSyntheticSizesAndSeeds() {
    const std::vector<int> sizes = {10, 25, 50};
    const std::vector<int> slacks = {50, 400};

    for (int n : sizes) {
        for (int slack : slacks) {
            TestGenConfig cfg;
            cfg.seed = static_cast<uint32_t>(n * 100 + slack);
            cfg.windowSlack = slack;

            Solution planted(n);
            Problem prob = generateTestCase(n, cfg, &planted);
            require(planted.feasible, "Planted solution must be feasible");

            Solution sol = buildInitialSolution(prob, 42);
            require(sol.feasible, "buildInitialSolution must find a feasible tour on synthetic benchmark");
            verifyConsistentEvaluation(prob, sol);

            for (uint32_t seed : {0u, 7u, 123u}) {
                Solution nfn = nearestFeasibleNeighbor(prob, seed);
                if (nfn.feasible) {
                    verifyConsistentEvaluation(prob, nfn);
                }
                Solution ins = greedyInsertion(prob, seed);
                if (ins.feasible) {
                    verifyConsistentEvaluation(prob, ins);
                }
            }
        }
    }
}

}

int main() {
    testSingleCustomerConstructive();
    testLookaheadAvoidsGreedyTrap();
    testInfeasibleInstanceDetection();
    testSyntheticSizesAndSeeds();

    std::cout << "[PASS] All Heuristic unit tests passed successfully!\n";
    return 0;
}
