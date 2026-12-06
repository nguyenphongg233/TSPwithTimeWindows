#include "init_heuristic.hpp"
#include "model.hpp"
#include "sa_solver.hpp"
#include "tabu_solver.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>
#include <sstream>
#include <vector>

using namespace metaheuristics;

namespace {

Instance makeSyntheticFeasibleInstance(int n, uint32_t seed, int windowSlack) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> coordDist(0, 500);
    std::uniform_int_distribution<int> servDist(5, 20);
    std::uniform_int_distribution<int> slackDist(0, windowSlack);

    std::vector<int> x(n + 1, 0), y(n + 1, 0);
    for (int i = 0; i <= n; i++) {
        x[i] = coordDist(rng);
        y[i] = coordDist(rng);
    }

    Instance inst(n);
    for (int u = 0; u <= n; u++) {
        for (int v = 0; v <= n; v++) {
            if (u == v) continue;
            double dx = static_cast<double>(x[u] - x[v]);
            double dy = static_cast<double>(y[u] - y[v]);
            inst.travelMatrix[static_cast<size_t>(u) * (n + 1) + v] =
                static_cast<int>(std::llround(std::sqrt(dx * dx + dy * dy)));
        }
    }

    // Plant a feasible tour 1..n shuffled.
    std::vector<int> planted(n);
    for (int i = 0; i < n; i++) planted[i] = i + 1;
    std::shuffle(planted.begin(), planted.end(), rng);

    int64_t t = 0;
    int prev = 0;
    for (int u : planted) {
        t += inst.travel(prev, u);
        int s = servDist(rng);
        int e = std::max<int>(0, static_cast<int>(t) - slackDist(rng));
        int l = static_cast<int>(t) + s + slackDist(rng);
        inst.earliest[u] = e;
        inst.latest[u] = l;
        inst.service[u] = s;
        inst.latestStart[u] = l - s;
        t += s;
        prev = u;
    }

    inst.preprocess(40);
    return inst;
}

void testModelAndEvaluator() {
    std::istringstream iss(
        "3\n"
        "0 50 5\n"
        "10 80 10\n"
        "20 120 5\n"
        "0 10 25 40\n"
        "10 0 12 30\n"
        "25 12 0 15\n"
        "40 30 15 0\n");

    Instance inst;
    assert(inst.loadFromStream(iss));
    assert(inst.n == 3);
    assert(inst.travel(0, 1) == 10);
    assert(inst.travel(1, 2) == 12);
    assert(inst.travel(2, 3) == 15);

    // Feasible tour: 0 -> 1 -> 2 -> 3
    // k=1 (u=1): arr=10, start=10, fin=15 <= 50
    // k=2 (u=2): arr=27, start=27, fin=37 <= 80
    // k=3 (u=3): arr=52, start=52, fin=57 <= 120
    RouteSolution sol(3);
    sol.tour = {0, 1, 2, 3};
    assert(evaluateFullRoute(inst, sol, true));
    assert(sol.feasible);
    assert(sol.penalty == 0);
    assert(sol.travelCost == 37);
    assert(sol.completionTime == 57);

    // Invalid permutation (duplicate customer).
    RouteSolution bad(3);
    bad.tour = {0, 1, 1, 3};
    assert(!evaluateFullRoute(inst, bad, true));
    assert(!bad.feasible);

    // Suffix evaluation matches full evaluation.
    RouteSolution sfx = sol;
    std::swap(sfx.tour[2], sfx.tour[3]);
    evaluateSuffix(inst, sfx, 2);
    RouteSolution full = sfx;
    evaluateFullRoute(inst, full, true);
    assert(sfx.travelCost == full.travelCost);
    assert(sfx.penalty == full.penalty);
    assert(sfx.completionTime == full.completionTime);
    assert(sfx.feasible == full.feasible);

    std::cout << "[PASS] testModelAndEvaluator\n";
}

void testSAAndTabuOnSynthetic() {
    for (int n : {15, 40}) {
        Instance inst = makeSyntheticFeasibleInstance(n, 100 + static_cast<uint32_t>(n), 150);

        SAConfig saCfg;
        saCfg.timeLimitSec = 0.30;
        saCfg.seed = 42;
        SAStats saStats;
        RouteSolution saSol = solveSA(inst, saCfg, &saStats);
        assert(evaluateFullRoute(inst, saSol, true));
        assert(saSol.feasible);
        assert(saSol.penalty == 0);
        assert(saStats.iterations > 0);

        TabuConfig tsCfg;
        tsCfg.timeLimitSec = 0.30;
        tsCfg.seed = 42;
        TabuStats tsStats;
        RouteSolution tsSol = solveTabu(inst, tsCfg, &tsStats);
        assert(evaluateFullRoute(inst, tsSol, true));
        assert(tsSol.feasible);
        assert(tsSol.penalty == 0);
        assert(tsStats.iterations > 0);

        std::cout << "[PASS] testSAAndTabuOnSynthetic (N=" << n
                  << " | SA=" << saSol.travelCost
                  << " | TS=" << tsSol.travelCost << ")\n";
    }
}

void testReproducibility() {
    Instance inst = makeSyntheticFeasibleInstance(20, 777, 120);

    // Fixed tiny budget isn't wall-clock deterministic across runs, so verify that
    // buildInitialSolution is strictly deterministic for a generous time cap.
    RouteSolution init1 = buildInitialSolution(inst, 123, 5.0);
    RouteSolution init2 = buildInitialSolution(inst, 123, 5.0);
    assert(init1.tour == init2.tour);
    assert(init1.travelCost == init2.travelCost);
    assert(init1.penalty == init2.penalty);

    std::cout << "[PASS] testReproducibility\n";
}

} // namespace

int main() {
    testModelAndEvaluator();
    testSAAndTabuOnSynthetic();
    testReproducibility();
    std::cout << "All metaheuristics tests passed!\n";
    return 0;
}
