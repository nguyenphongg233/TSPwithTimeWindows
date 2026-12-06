#include "init_heuristic.hpp"
#include <algorithm>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

namespace metaheuristics {

namespace {

bool isBetterInit(const RouteSolution &cand, const RouteSolution &best) noexcept {
    if (cand.feasible && !best.feasible) return true;
    if (!cand.feasible && best.feasible) return false;
    if (cand.feasible && best.feasible) {
        return cand.travelCost < best.travelCost;
    }
    if (cand.penalty != best.penalty) {
        return cand.penalty < best.penalty;
    }
    return cand.travelCost < best.travelCost;
}

RouteSolution buildSortedOrder(const Instance &inst, int mode) {
    const int n = inst.n;
    RouteSolution sol(n);
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 1);

    if (mode == 0) {
        // Earliest Due Date (latest completion time).
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (inst.latest[a] != inst.latest[b]) return inst.latest[a] < inst.latest[b];
            return inst.earliest[a] < inst.earliest[b];
        });
    } else if (mode == 1) {
        // Earliest latestStart (l_u - s_u).
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            if (inst.latestStart[a] != inst.latestStart[b]) return inst.latestStart[a] < inst.latestStart[b];
            return inst.earliest[a] < inst.earliest[b];
        });
    } else {
        // Midpoint of time window.
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            int64_t ma = static_cast<int64_t>(inst.earliest[a]) + inst.latest[a];
            int64_t mb = static_cast<int64_t>(inst.earliest[b]) + inst.latest[b];
            if (ma != mb) return ma < mb;
            return inst.latest[a] < inst.latest[b];
        });
    }

    sol.tour[0] = 0;
    for (int k = 1; k <= n; k++) {
        sol.tour[k] = order[k - 1];
    }
    evaluateFullRoute(inst, sol, false);
    return sol;
}

RouteSolution buildLookaheadNearest(const Instance &inst,
                                    const std::vector<int> &urgentOrder,
                                    std::mt19937 &rng,
                                    bool randomized) {
    const int n = inst.n;
    RouteSolution sol(n);
    sol.tour[0] = 0;

    std::vector<uint8_t> visited(n + 1, 0);
    visited[0] = 1;

    int curr = 0;
    int64_t currTime = 0;

    std::uniform_real_distribution<double> wDist(0.2, 1.5);
    const double wTravel = randomized ? wDist(rng) : 1.0;
    const double wWait = randomized ? wDist(rng) : 0.6;
    const double wUrgency = randomized ? wDist(rng) : 0.4;
    const int topK = randomized ? 3 : 1;

    std::vector<std::pair<double, int>> cands;
    cands.reserve(n);

    for (int step = 1; step <= n; step++) {
        cands.clear();
        int bestFallback = -1;
        int64_t bestFallbackTardiness = std::numeric_limits<int64_t>::max();
        int64_t bestFallbackCost = std::numeric_limits<int64_t>::max();

        // Gather top-15 most urgent unvisited nodes for 1-step lookahead check.
        int urgentCheck[15];
        int urgentCnt = 0;
        for (int u : urgentOrder) {
            if (!visited[u]) {
                urgentCheck[urgentCnt++] = u;
                if (urgentCnt == 15) break;
            }
        }

        for (int v = 1; v <= n; v++) {
            if (visited[v]) continue;
            const int travelUV = inst.travel(curr, v);
            const int64_t arrV = currTime + travelUV;
            const int64_t startV = std::max<int64_t>(arrV, static_cast<int64_t>(inst.earliest[v]));
            const int64_t finV = startV + inst.service[v];
            const int64_t tardV = std::max<int64_t>(0, finV - inst.latest[v]);

            if (tardV == 0) {
                bool lookaheadOk = true;
                for (int idx = 0; idx < urgentCnt; idx++) {
                    int w = urgentCheck[idx];
                    if (w == v) continue;
                    int64_t arrW = finV + inst.travel(v, w);
                    int64_t finW = std::max<int64_t>(arrW, static_cast<int64_t>(inst.earliest[w])) + inst.service[w];
                    if (finW > inst.latest[w]) {
                        lookaheadOk = false;
                        break;
                    }
                }
                const int64_t waitV = std::max<int64_t>(0, static_cast<int64_t>(inst.earliest[v]) - arrV);
                const int64_t slackV = static_cast<int64_t>(inst.latest[v]) - finV;
                double score = wTravel * static_cast<double>(travelUV)
                             + wWait * static_cast<double>(waitV)
                             + wUrgency * static_cast<double>(slackV);
                if (!lookaheadOk) {
                    score += 1e7;
                }
                cands.emplace_back(score, v);
            } else {
                if (tardV < bestFallbackTardiness ||
                    (tardV == bestFallbackTardiness && travelUV < bestFallbackCost)) {
                    bestFallbackTardiness = tardV;
                    bestFallbackCost = travelUV;
                    bestFallback = v;
                }
            }
        }

        int chosen = -1;
        if (!cands.empty()) {
            const int k = std::min(topK, static_cast<int>(cands.size()));
            if (k == 1) {
                chosen = std::min_element(cands.begin(), cands.end())->second;
            } else {
                std::nth_element(cands.begin(), cands.begin() + k, cands.end());
                std::uniform_int_distribution<int> pick(0, k - 1);
                chosen = cands[pick(rng)].second;
            }
        } else {
            chosen = bestFallback;
        }

        visited[chosen] = 1;
        sol.tour[step] = chosen;
        const int64_t arr = currTime + inst.travel(curr, chosen);
        currTime = std::max<int64_t>(arr, static_cast<int64_t>(inst.earliest[chosen])) + inst.service[chosen];
        curr = chosen;
    }

    evaluateFullRoute(inst, sol, false);
    return sol;
}

} // namespace

RouteSolution buildInitialSolution(const Instance &inst, uint32_t seed, double maxTimeSec) {
    const int n = inst.n;
    if (n == 0) {
        RouteSolution empty(0);
        empty.feasible = true;
        return empty;
    }

    WallTimer timer;
    std::mt19937 rng(seed);

    std::vector<int> urgentOrder(n);
    std::iota(urgentOrder.begin(), urgentOrder.end(), 1);
    std::sort(urgentOrder.begin(), urgentOrder.end(), [&](int a, int b) {
        if (inst.latestStart[a] != inst.latestStart[b]) return inst.latestStart[a] < inst.latestStart[b];
        return inst.earliest[a] < inst.earliest[b];
    });

    RouteSolution best = buildSortedOrder(inst, 0);
    for (int mode = 1; mode <= 2; mode++) {
        RouteSolution cand = buildSortedOrder(inst, mode);
        if (isBetterInit(cand, best)) {
            best = std::move(cand);
        }
    }

    RouteSolution detLookahead = buildLookaheadNearest(inst, urgentOrder, rng, false);
    if (isBetterInit(detLookahead, best)) {
        best = std::move(detLookahead);
    }

    const int maxTrials = (n <= 100) ? 40 : (n <= 400 ? 15 : 6);
    for (int trial = 0; trial < maxTrials; trial++) {
        if (timer.isTimeUp(maxTimeSec)) break;
        RouteSolution cand = buildLookaheadNearest(inst, urgentOrder, rng, true);
        if (isBetterInit(cand, best)) {
            best = std::move(cand);
        }
    }

    return best;
}

} // namespace metaheuristics
