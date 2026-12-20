#include "heuristic.hpp"
#include "evaluator.hpp"
#include "utils.hpp"
#include <algorithm>
#include <limits>
#include <numeric>
#include <random>
#include <vector>

Solution nearestFeasibleNeighbor(const Problem &problem, uint32_t seed, const SpatioTemporalGraph *graph) {
    const int n = problem.n;
    Solution sol(n);
    if (n <= 0) {
        sol.feasible = true;
        return sol;
    }

    std::vector<uint8_t> visited(static_cast<size_t>(n + 1), 0);
    std::mt19937 rng(seed);

    std::vector<int> localUrgent;
    const std::vector<int> *urgentPtrVec = nullptr;
    if (graph != nullptr) {
        urgentPtrVec = &graph->urgentOrder();
    } else {
        localUrgent.resize(static_cast<size_t>(n));
        std::iota(localUrgent.begin(), localUrgent.end(), 1);
        std::sort(localUrgent.begin(), localUrgent.end(), [&](int a, int b) {
            return (problem.customers[a].l - problem.customers[a].s) <
                   (problem.customers[b].l - problem.customers[b].s);
        });
        urgentPtrVec = &localUrgent;
    }
    const auto &urgentOrder = *urgentPtrVec;

    int curr = 0;
    int64_t currentTime = 0;
    int urgentPtr = 0;

    struct CandInfo {
        int64_t score;
        int64_t finish;
        int node;
        bool operator<(const CandInfo &other) const noexcept {
            return score < other.score;
        }
    };
    std::vector<CandInfo> safeCands;
    safeCands.reserve(static_cast<size_t>(std::min(n, 256)));

    std::vector<int> seenStamp;
    int stamp = 1;
    const bool useSparsePool = (graph != nullptr && n > 600);
    if (useSparsePool) {
        seenStamp.assign(static_cast<size_t>(n + 1), 0);
    }

    for (int step = 0; step < n; step++) {
        while (urgentPtr < n && visited[urgentOrder[urgentPtr]]) {
            urgentPtr++;
        }

        safeCands.clear();
        int fallbackCand = -1;
        int64_t fallbackFinish = std::numeric_limits<int64_t>::max();

        auto evaluateCandidate = [&](int u) {
            if (visited[u]) return;
            const int travel = problem.getTravel(curr, u);
            const int64_t arrival = currentTime + travel;
            const int64_t start = std::max<int64_t>(arrival, problem.customers[u].e);
            const int64_t finishedTime = start + problem.customers[u].s;
            if (finishedTime > problem.customers[u].l) return;

            if (finishedTime < fallbackFinish) {
                fallbackFinish = finishedTime;
                fallbackCand = u;
            }

            bool safe = true;
            int checked = 0;
            const int lookLimit = (n > 500) ? 45 : 25;
            for (int idx = urgentPtr; idx < n && checked < lookLimit; idx++) {
                const int w = urgentOrder[idx];
                if (visited[w]) continue;
                checked++;
                if (w == u) continue;
                const int64_t earliestFinishW = std::max<int64_t>(
                    finishedTime + problem.getTravel(u, w),
                    problem.customers[w].e
                ) + problem.customers[w].s;
                if (earliestFinishW > problem.customers[w].l) {
                    safe = false;
                    break;
                }
            }

            if (safe) {
                const int64_t waitTime = start - arrival;
                const int64_t urgencySlack = std::max<int64_t>(0, static_cast<int64_t>(problem.customers[u].l) - finishedTime);
                const int64_t score = (seed != 0 && n > 500 && (seed & 1U) != 0U)
                    ? (finishedTime + waitTime + urgencySlack / 8)
                    : (finishedTime + waitTime);
                safeCands.push_back({score, finishedTime, u});
            }
        };

        if (!useSparsePool) {
            for (int u = 1; u <= n; u++) {
                evaluateCandidate(u);
            }
        } else {
            stamp++;
            for (int u : graph->outCandidates(curr)) {
                if (!visited[u] && seenStamp[u] != stamp) {
                    seenStamp[u] = stamp;
                    evaluateCandidate(u);
                }
            }
            int scannedUrgent = 0;
            for (int idx = urgentPtr; idx < n && scannedUrgent < 128; idx++) {
                const int u = urgentOrder[idx];
                if (visited[u]) continue;
                scannedUrgent++;
                if (seenStamp[u] != stamp) {
                    seenStamp[u] = stamp;
                    evaluateCandidate(u);
                }
            }
            if (safeCands.empty() && fallbackCand == -1) {
                for (int idx = urgentPtr; idx < n; idx++) {
                    const int u = urgentOrder[idx];
                    if (!visited[u] && seenStamp[u] != stamp) {
                        seenStamp[u] = stamp;
                        evaluateCandidate(u);
                        if (!safeCands.empty()) break;
                    }
                }
            }
        }

        int candidate = -1;
        int64_t chosenFinish = -1;

        if (!safeCands.empty()) {
            if (seed == 0 || safeCands.size() == 1) {
                auto bestIt = std::min_element(safeCands.begin(), safeCands.end(), [&](const CandInfo &a, const CandInfo &b) {
                    if (a.score != b.score) return a.score < b.score;
                    return problem.customers[a.node].l < problem.customers[b.node].l;
                });
                candidate = bestIt->node;
                chosenFinish = bestIt->finish;
            } else {
                const int k = std::min(3, static_cast<int>(safeCands.size()));
                std::partial_sort(safeCands.begin(), safeCands.begin() + k, safeCands.end());
                std::uniform_int_distribution<int> pickDist(0, k - 1);
                const int idx = pickDist(rng);
                candidate = safeCands[idx].node;
                chosenFinish = safeCands[idx].finish;
            }
        } else {
            candidate = fallbackCand;
            chosenFinish = fallbackFinish;
        }

        if (candidate == -1) {
            for (int idx = urgentPtr; idx < n; idx++) {
                const int u = urgentOrder[idx];
                if (!visited[u]) {
                    sol.route[step++] = u;
                    visited[u] = 1;
                }
            }
            sol.feasible = false;
            return sol;
        }

        sol.finishTime[step] = chosenFinish;
        sol.route[step] = candidate;
        sol.travelCost += problem.getTravel(curr, candidate);
        currentTime = chosenFinish;
        curr = candidate;
        visited[candidate] = 1;
    }

    sol.completionTime = currentTime;
    sol.feasible = true;
    return sol;
}

namespace {

void recomputePrefixFinish(const Problem &problem,
                           const std::vector<int> &route,
                           std::vector<int64_t> &prefixFinish,
                           int startIdx = 0) {
    const int m = static_cast<int>(route.size());
    prefixFinish.resize(static_cast<size_t>(m));
    int64_t currTime = (startIdx <= 0) ? 0 : prefixFinish[startIdx - 1];
    int prevNode = (startIdx <= 0) ? 0 : route[startIdx - 1];

    for (int k = std::max(0, startIdx); k < m; k++) {
        const int v = route[k];
        const int64_t arrV = currTime + problem.getTravel(prevNode, v);
        const int64_t stV = std::max<int64_t>(arrV, problem.customers[v].e);
        currTime = stV + problem.customers[v].s;
        prefixFinish[k] = currTime;
        prevNode = v;
    }
}

int findBestInsertionPos(const Problem &problem,
                         const std::vector<int> &route,
                         const std::vector<int64_t> &prefixFinish,
                         int u,
                         int mode) {
    const int m = static_cast<int>(route.size());
    int bestPos = -1;
    int64_t bestScore = std::numeric_limits<int64_t>::max();
    int64_t bestSecondary = std::numeric_limits<int64_t>::max();

    const int64_t latestStartU = static_cast<int64_t>(problem.customers[u].l) - problem.customers[u].s;
    int maxPos = m;
    int minPos = 0;
    if (m > 200) {
        auto itMax = std::upper_bound(prefixFinish.begin(), prefixFinish.end(), latestStartU);
        maxPos = static_cast<int>(itMax - prefixFinish.begin());
        const int64_t earlyBound = std::max<int64_t>(0, static_cast<int64_t>(problem.customers[u].e) - 1800);
        auto itMin = std::lower_bound(prefixFinish.begin(), prefixFinish.end(), earlyBound);
        minPos = std::max(0, static_cast<int>(itMin - prefixFinish.begin()) - 12);
    }

    for (int pos = maxPos; pos >= minPos; pos--) {
        const int prevNode = (pos == 0) ? 0 : route[pos - 1];
        const int64_t prevTime = (pos == 0) ? 0 : prefixFinish[pos - 1];

        const int64_t arrivalU = prevTime + problem.getTravel(prevNode, u);
        const int64_t startU = std::max<int64_t>(arrivalU, problem.customers[u].e);
        const int64_t finishU = startU + problem.customers[u].s;
        if (finishU > problem.customers[u].l) continue;

        int64_t deltaCost = 0;
        if (pos == m) {
            deltaCost = problem.getTravel(prevNode, u);
        } else {
            const int nextNode = route[pos];
            deltaCost = problem.getTravel(prevNode, u)
                      + problem.getTravel(u, nextNode)
                      - problem.getTravel(prevNode, nextNode);
        }

        if (mode == 1 && deltaCost > bestScore) continue;

        int64_t currTime = finishU;
        int currNode = u;
        int64_t pushedDelay = 0;
        bool ok = true;

        for (int k = pos; k < m; k++) {
            const int v = route[k];
            const int64_t arrV = currTime + problem.getTravel(currNode, v);
            const int64_t stV = std::max<int64_t>(arrV, problem.customers[v].e);
            const int64_t finV = stV + problem.customers[v].s;
            if (finV > problem.customers[v].l) {
                ok = false;
                break;
            }
            currTime = finV;
            currNode = v;

            if (currTime <= prefixFinish[k]) {
                pushedDelay = 0;
                break;
            }
            pushedDelay = currTime - prefixFinish[k];
        }

        if (!ok) continue;

        const int64_t waitU = startU - arrivalU;
        const int64_t primary = (mode == 0) ? (deltaCost + pushedDelay + waitU / 2) : deltaCost;
        const int64_t secondary = finishU;

        if (primary < bestScore || (primary == bestScore && secondary < bestSecondary)) {
            bestScore = primary;
            bestSecondary = secondary;
            bestPos = pos;
        }
    }

    return bestPos;
}

void fastCompressRoute(const Problem &problem,
                       std::vector<int> &route,
                       std::vector<int64_t> &prefixFinish) {
    const int m = static_cast<int>(route.size());
    if (m <= 2) return;

    std::vector<std::pair<int64_t, int>> detours;
    detours.reserve(static_cast<size_t>(m));
    for (int i = 0; i < m; i++) {
        const int u = route[i];
        const int prev = (i == 0) ? 0 : route[i - 1];
        const int64_t saving = (i == m - 1)
            ? problem.getTravel(prev, u)
            : (problem.getTravel(prev, u) + problem.getTravel(u, route[i + 1]) - problem.getTravel(prev, route[i + 1]));
        if (saving > 20) {
            detours.push_back({saving, u});
        }
    }
    std::sort(detours.rbegin(), detours.rend());
    const int limit = std::min(40, static_cast<int>(detours.size()));

    for (int idx = 0; idx < limit; idx++) {
        const int u = detours[idx].second;
        auto it = std::find(route.begin(), route.end(), u);
        if (it == route.end()) continue;
        const int i = static_cast<int>(it - route.begin());

        const int prevI = (i == 0) ? 0 : route[i - 1];
        const int64_t oldSaving = (i == m - 1)
            ? problem.getTravel(prevI, u)
            : (problem.getTravel(prevI, u) + problem.getTravel(u, route[i + 1]) - problem.getTravel(prevI, route[i + 1]));

        route.erase(route.begin() + i);
        recomputePrefixFinish(problem, route, prefixFinish, i);

        int pos = findBestInsertionPos(problem, route, prefixFinish, u, 1);
        if (pos == -1) pos = i;

        const int prevP = (pos == 0) ? 0 : route[pos - 1];
        const int tm = m - 1;
        const int64_t newCost = (pos == tm)
            ? problem.getTravel(prevP, u)
            : (problem.getTravel(prevP, u) + problem.getTravel(u, route[pos]) - problem.getTravel(prevP, route[pos]));

        if (newCost > oldSaving) {
            pos = i;
        }
        route.insert(route.begin() + pos, u);
        recomputePrefixFinish(problem, route, prefixFinish, std::min(i, pos));
    }
}

Solution runInsertionWithOrder(const Problem &problem,
                               const std::vector<int> &order,
                               int mode,
                               uint32_t seed = 0) {
    const int n = problem.n;
    std::vector<int> route;
    route.reserve(static_cast<size_t>(n));
    std::vector<int64_t> prefixFinish;
    prefixFinish.reserve(static_cast<size_t>(n));
    std::vector<int> uninserted;

    for (int u : order) {
        const int bestPos = findBestInsertionPos(problem, route, prefixFinish, u, mode);
        if (bestPos != -1) {
            route.insert(route.begin() + bestPos, u);
            recomputePrefixFinish(problem, route, prefixFinish, bestPos);
        } else {
            uninserted.push_back(u);
        }
    }

    for (int round = 0; round < 2 && !uninserted.empty(); round++) {
        fastCompressRoute(problem, route, prefixFinish);
        std::vector<int> remaining;
        for (int u : uninserted) {
            const int pos = findBestInsertionPos(problem, route, prefixFinish, u, 0);
            if (pos != -1) {
                route.insert(route.begin() + pos, u);
                recomputePrefixFinish(problem, route, prefixFinish, pos);
            } else {
                remaining.push_back(u);
            }
        }
        uninserted = std::move(remaining);
    }

    if (seed > 0 && !uninserted.empty() && route.size() > 5) {
        std::mt19937 rng(seed);
        for (int iter = 0; iter < 30 && !uninserted.empty(); iter++) {
            const int targetU = uninserted[rng() % uninserted.size()];
            const int targetDeadline = problem.customers[targetU].l;
            const int m = static_cast<int>(route.size());

            std::vector<std::pair<int64_t, int>> ejectCandidates;
            for (int i = 0; i < m; i++) {
                const int64_t prevTime = (i == 0) ? 0 : prefixFinish[i - 1];
                if (prevTime > targetDeadline) break;
                const int v = route[i];
                const int prev = (i == 0) ? 0 : route[i - 1];
                const int64_t detour = (i == m - 1)
                    ? problem.getTravel(prev, v)
                    : (problem.getTravel(prev, v) + problem.getTravel(v, route[i + 1]) - problem.getTravel(prev, route[i + 1]));
                const int64_t slackV = problem.customers[v].l - prefixFinish[i];
                ejectCandidates.push_back({detour * 3 + slackV / 2, i});
            }

            if (ejectCandidates.empty()) break;
            std::sort(ejectCandidates.rbegin(), ejectCandidates.rend());

            const int poolSize = std::min(20, static_cast<int>(ejectCandidates.size()));
            const int kickCount = std::min(poolSize, 2 + static_cast<int>(rng() % 5));

            std::vector<int> backupRoute = route;
            std::vector<int64_t> backupFinish = prefixFinish;
            std::vector<int> backupUninserted = uninserted;

            std::vector<int> kickIndices;
            for (int p = 0; p < poolSize; p++) kickIndices.push_back(ejectCandidates[p].second);
            std::shuffle(kickIndices.begin(), kickIndices.end(), rng);
            kickIndices.resize(static_cast<size_t>(kickCount));
            std::sort(kickIndices.rbegin(), kickIndices.rend());

            std::vector<int> kickedNodes;
            for (int rmIdx : kickIndices) {
                kickedNodes.push_back(route[rmIdx]);
                route.erase(route.begin() + rmIdx);
            }
            recomputePrefixFinish(problem, route, prefixFinish, kickIndices.back());

            std::vector<int> toInsert = uninserted;
            std::shuffle(toInsert.begin(), toInsert.end(), rng);
            std::sort(kickedNodes.begin(), kickedNodes.end(), [&](int a, int b) {
                return problem.customers[a].l < problem.customers[b].l;
            });
            toInsert.insert(toInsert.end(), kickedNodes.begin(), kickedNodes.end());

            std::vector<int> newUninserted;
            for (int u : toInsert) {
                const int pos = findBestInsertionPos(problem, route, prefixFinish, u, 0);
                if (pos != -1) {
                    route.insert(route.begin() + pos, u);
                    recomputePrefixFinish(problem, route, prefixFinish, pos);
                } else {
                    newUninserted.push_back(u);
                }
            }

            if (newUninserted.size() <= backupUninserted.size()) {
                uninserted = std::move(newUninserted);
                if (!uninserted.empty() && iter % 4 == 3) {
                    fastCompressRoute(problem, route, prefixFinish);
                }
            } else {
                route = std::move(backupRoute);
                prefixFinish = std::move(backupFinish);
                uninserted = std::move(backupUninserted);
            }
        }
    }

    if (!uninserted.empty()) {
        Solution failed(n);
        failed.route = std::move(route);
        for (int u : uninserted) failed.route.push_back(u);
        failed.feasible = false;
        return failed;
    }

    Solution sol(n);
    sol.route = std::move(route);
    evaluateSolution(problem, sol);
    return sol;
}

}

Solution greedyInsertion(const Problem &problem, uint32_t seed) {
    const int n = problem.n;
    std::vector<int> baseOrder(static_cast<size_t>(n));
    std::iota(baseOrder.begin(), baseOrder.end(), 1);

    if (seed == 0) {
        std::vector<int> orderByL = baseOrder;
        std::sort(orderByL.begin(), orderByL.end(), [&](int a, int b) {
            if (problem.customers[a].l != problem.customers[b].l)
                return problem.customers[a].l < problem.customers[b].l;
            return problem.customers[a].e < problem.customers[b].e;
        });

        std::vector<int> orderByMid = baseOrder;
        std::sort(orderByMid.begin(), orderByMid.end(), [&](int a, int b) {
            const int64_t midA = static_cast<int64_t>(problem.customers[a].e) + problem.customers[a].l;
            const int64_t midB = static_cast<int64_t>(problem.customers[b].e) + problem.customers[b].l;
            if (midA != midB) return midA < midB;
            return problem.customers[a].l < problem.customers[b].l;
        });

        Solution bestSol = runInsertionWithOrder(problem, orderByL, 0, 0);

        Solution midSol = runInsertionWithOrder(problem, orderByMid, 0, 0);
        if (midSol.feasible && (!bestSol.feasible || midSol.travelCost < bestSol.travelCost)) {
            bestSol = std::move(midSol);
        }
        return bestSol;
    }

    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> noiseDist(-150, 150);
    std::vector<std::pair<int64_t, int>> keyedOrder(static_cast<size_t>(n));

    const int strategy = static_cast<int>(seed % 3);
    for (int i = 0; i < n; i++) {
        const int u = i + 1;
        int64_t key = 0;
        if (strategy == 0) {
            key = problem.customers[u].l + noiseDist(rng);
        } else if (strategy == 1) {
            key = (static_cast<int64_t>(problem.customers[u].e) + problem.customers[u].l) / 2 + noiseDist(rng);
        } else {
            key = problem.customers[u].e + problem.customers[u].s + noiseDist(rng);
        }
        keyedOrder[i] = {key, u};
    }
    std::sort(keyedOrder.begin(), keyedOrder.end());

    std::vector<int> randOrder(static_cast<size_t>(n));
    for (int i = 0; i < n; i++) randOrder[i] = keyedOrder[i].second;

    return runInsertionWithOrder(problem, randOrder, 0, seed);
}

Solution buildInitialSolution(const Problem &problem,
                              uint32_t baseSeed,
                              double maxInitTimeSec,
                              const SpatioTemporalGraph *graph) {
    Timer t0;
    Solution bestSol = nearestFeasibleNeighbor(problem, 0, graph);

    if (problem.n <= 1200 && !t0.isTimeUp(maxInitTimeSec * 0.5)) {
        Solution insSol = greedyInsertion(problem, 0);
        if (insSol.feasible && (!bestSol.feasible || insSol.travelCost < bestSol.travelCost)) {
            bestSol = std::move(insSol);
        }
    }

    int id = 0;
    std::mt19937 seedGen(baseSeed);
    const int maxTries = (problem.n > 2000) ? 16 : 500;

    while (id < maxTries && !t0.isTimeUp(maxInitTimeSec * 0.65) && !bestSol.feasible) {
        id++;
        uint32_t currentSeed = seedGen();
        if (currentSeed == 0) currentSeed = static_cast<uint32_t>(id);

        Solution candNFN = nearestFeasibleNeighbor(problem, currentSeed, graph);
        if (candNFN.feasible) {
            bestSol = std::move(candNFN);
            break;
        }

        if (problem.n <= 1200 && !t0.isTimeUp(maxInitTimeSec * 0.65)) {
            Solution candIns = greedyInsertion(problem, currentSeed);
            if (candIns.feasible) {
                bestSol = std::move(candIns);
                break;
            }
        }
    }

    return bestSol;
}
