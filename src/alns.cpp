#include "alns.hpp"
#include "evaluator.hpp"
#include "heuristic.hpp"
#include "local_search.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>

namespace {

void updatePartialFinish(const Problem &prob, Solution &sol, int startIdx = 0) {
    int m = static_cast<int>(sol.route.size());
    sol.finishTime.resize(m);
    if (m == 0) {
        sol.completionTime = 0;
        sol.feasible = (prob.n == 0);
        return;
    }

    int start = std::max(0, startIdx);
    int64_t currTime = (start == 0) ? 0 : sol.finishTime[start - 1];
    int prevNode = (start == 0) ? 0 : sol.route[start - 1];

    for (int k = start; k < m; k++) {
        int v = sol.route[k];
        int64_t arr = currTime + prob.getTravel(prevNode, v);
        int64_t st = std::max<int64_t>(arr, prob.customers[v].e);
        currTime = st + prob.customers[v].s;
        sol.finishTime[k] = currTime;
        prevNode = v;
    }
    sol.completionTime = sol.finishTime.back();
    sol.feasible = (m == prob.n);
}

void recomputeTotalTravelCost(const Problem &prob, Solution &sol) {
    int64_t cost = 0;
    int prevNode = 0;
    for (int u : sol.route) {
        cost += prob.getTravel(prevNode, u);
        prevNode = u;
    }
    sol.travelCost = cost;
}

struct InsertionCandidate {
    int bestPos = -1;
    int64_t bestScore = std::numeric_limits<int64_t>::max();
    int64_t secondScore = std::numeric_limits<int64_t>::max();
    int64_t thirdScore = std::numeric_limits<int64_t>::max();
};

constexpr int64_t INFEASIBLE_SLACK = -1000000000000000LL;

void computeMaxLatestStart(const Problem &prob,
                           const Solution &sol,
                           std::vector<int64_t> &maxLatestStart) {
    const int m = static_cast<int>(sol.route.size());
    maxLatestStart.resize(m);
    if (m == 0) return;

    const int lastNode = sol.route[m - 1];
    const int64_t lastCap = static_cast<int64_t>(prob.customers[lastNode].l) - prob.customers[lastNode].s;
    maxLatestStart[m - 1] = (prob.customers[lastNode].e <= lastCap) ? lastCap : INFEASIBLE_SLACK;

    for (int k = m - 2; k >= 0; k--) {
        if (maxLatestStart[k + 1] <= INFEASIBLE_SLACK / 2) {
            maxLatestStart[k] = INFEASIBLE_SLACK;
            continue;
        }
        const int v = sol.route[k];
        const int w = sol.route[k + 1];
        const int64_t ownCap = static_cast<int64_t>(prob.customers[v].l) - prob.customers[v].s;
        const int64_t propCap = maxLatestStart[k + 1] - prob.getTravel(v, w) - prob.customers[v].s;
        const int64_t limitB = std::min(ownCap, propCap);
        maxLatestStart[k] = (prob.customers[v].e <= limitB) ? limitB : INFEASIBLE_SLACK;
    }
}

InsertionCandidate evaluateInsertionsForNode(const Problem &prob,
                                             const Solution &sol,
                                             const std::vector<int64_t> &maxLatestStart,
                                             int u,
                                             bool preserveSlack,
                                             bool trackThird = false,
                                             int64_t noiseAmp = 0,
                                             uint32_t noiseSeed = 0) {
    InsertionCandidate res;
    const int m = static_cast<int>(sol.route.size());
    const int64_t latestStartU = static_cast<int64_t>(prob.customers[u].l) - prob.customers[u].s;
    if (prob.customers[u].e > latestStartU) {
        return res;
    }

    auto itMax = std::upper_bound(sol.finishTime.begin(), sol.finishTime.end(), latestStartU);
    int maxPos = static_cast<int>(itMax - sol.finishTime.begin());

    int64_t earlyBound = std::max<int64_t>(0, static_cast<int64_t>(prob.customers[u].e) - 1200);
    auto itMin = std::lower_bound(sol.finishTime.begin(), sol.finishTime.end(), earlyBound);
    int minPos = std::max(0, static_cast<int>(itMin - sol.finishTime.begin()) - 5);

    const uint32_t noiseSpan = (noiseAmp > 0)
        ? static_cast<uint32_t>(2 * noiseAmp + 1)
        : 0U;

    auto scanRange = [&](int fromPos, int toPos) {
        for (int pos = toPos; pos >= fromPos; pos--) {
            const int prevNode = (pos == 0) ? 0 : sol.route[pos - 1];
            const int64_t prevTime = (pos == 0) ? 0 : sol.finishTime[pos - 1];

            const int64_t arrivalU = prevTime + prob.getTravel(prevNode, u);
            if (arrivalU > latestStartU) continue;
            const int64_t startU = std::max<int64_t>(arrivalU, prob.customers[u].e);
            const int64_t finishU = startU + prob.customers[u].s;

            int64_t deltaCost = 0;
            int64_t pushedDelay = 0;

            if (pos == m) {
                deltaCost = prob.getTravel(prevNode, u);
            } else {
                const int nextNode = sol.route[pos];
                const int64_t arrNext = finishU + prob.getTravel(u, nextNode);
                if (arrNext > maxLatestStart[pos]) continue;

                deltaCost = static_cast<int64_t>(prob.getTravel(prevNode, u))
                          + prob.getTravel(u, nextNode)
                          - prob.getTravel(prevNode, nextNode);

                if (preserveSlack) {
                    const int64_t newFinishNext = std::max<int64_t>(arrNext, prob.customers[nextNode].e)
                                                + prob.customers[nextNode].s;
                    pushedDelay = std::max<int64_t>(0, newFinishNext - sol.finishTime[pos]);
                }
            }

            const int64_t cutoff = trackThird ? res.thirdScore : res.secondScore;
            if (!preserveSlack && noiseSpan == 0U && deltaCost >= cutoff) continue;

            const int64_t waitU = startU - arrivalU;
            int64_t score = preserveSlack ? (deltaCost + pushedDelay / 2 + waitU / 3) : deltaCost;
            if (noiseSpan > 0U) {
                uint32_t h = (static_cast<uint32_t>(u) * 2654435761U)
                           ^ (static_cast<uint32_t>(prevNode + 1) * 2246822519U)
                           ^ noiseSeed;
                h ^= (h >> 16);
                const int64_t jitter = static_cast<int64_t>(h % noiseSpan) - noiseAmp;
                score = std::max<int64_t>(0, score + jitter);
            }

            if (score < res.bestScore) {
                res.thirdScore = res.secondScore;
                res.secondScore = res.bestScore;
                res.bestScore = score;
                res.bestPos = pos;
            } else if (score < res.secondScore) {
                res.thirdScore = res.secondScore;
                res.secondScore = score;
            } else if (score < res.thirdScore) {
                res.thirdScore = score;
            }
        }
    };

    scanRange(minPos, maxPos);
    if (res.bestPos == -1 && minPos > 0) {
        scanRange(0, minPos - 1);
    }
    return res;
}

int64_t sampleRepairNoiseAmp(const Solution &sol, std::mt19937 &rng, uint32_t &outSeed) {
    if (sol.route.empty() || (rng() % 5 != 0)) {
        outSeed = 0;
        return 0;
    }
    outSeed = rng();
    const int64_t avgEdge = std::max<int64_t>(20, sol.travelCost / static_cast<int64_t>(sol.route.size()));
    return std::max<int64_t>(1, avgEdge / 20);
}

}

void RandomRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    int m = static_cast<int>(sol.route.size());
    int k = std::min(removeCount, m);
    for (int i = 0; i < k; i++) {
        int idx = static_cast<int>(rng() % sol.route.size());
        removed.push_back(sol.route[idx]);
        sol.route.erase(sol.route.begin() + idx);
    }
    updatePartialFinish(prob, sol, 0);
    recomputeTotalTravelCost(prob, sol);
}

void SegmentRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    int m = static_cast<int>(sol.route.size());
    int k = std::min(removeCount, m);
    if (k <= 0) return;

    int startIdx = (m > k) ? static_cast<int>(rng() % (m - k + 1)) : 0;
    removed.insert(removed.end(), sol.route.begin() + startIdx, sol.route.begin() + startIdx + k);
    sol.route.erase(sol.route.begin() + startIdx, sol.route.begin() + startIdx + k);
    updatePartialFinish(prob, sol, startIdx);
    recomputeTotalTravelCost(prob, sol);
}

void WorstRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    int m = static_cast<int>(sol.route.size());
    int k = std::min(removeCount, m);
    if (k <= 0) return;

    std::vector<std::pair<int64_t, int>> costs;
    costs.reserve(m);
    for (int i = 0; i < m; i++) {
        int u = sol.route[i];
        int prev = (i == 0) ? 0 : sol.route[i - 1];
        int64_t detour = (i == m - 1)
            ? prob.getTravel(prev, u)
            : (prob.getTravel(prev, u) + prob.getTravel(u, sol.route[i + 1]) - prob.getTravel(prev, sol.route[i + 1]));
        int64_t noise = static_cast<int64_t>(rng() % 40);
        costs.push_back({detour + noise, i});
    }
    std::partial_sort(costs.begin(), costs.begin() + k, costs.end(), std::greater<>());

    std::vector<int> indices(k);
    for (int i = 0; i < k; i++) indices[i] = costs[i].second;
    std::sort(indices.rbegin(), indices.rend());

    for (int idx : indices) {
        removed.push_back(sol.route[idx]);
        sol.route.erase(sol.route.begin() + idx);
    }
    updatePartialFinish(prob, sol, indices.back());
    recomputeTotalTravelCost(prob, sol);
}

void RelatedRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    const int m = static_cast<int>(sol.route.size());
    const int k = std::min(removeCount, m);
    if (k <= 0) return;

    if (cachedProb != &prob || cachedN != prob.n) {
        cachedProb = &prob;
        cachedN = prob.n;
        int maxL = 1;
        for (int u = 1; u <= prob.n; u++) {
            maxL = std::max(maxL, prob.customers[u].l);
        }
        int maxT = 1;
        for (int u = 0; u <= prob.n; u++) {
            for (int v = 1; v <= prob.n; v++) {
                if (u == v) continue;
                int d = prob.getTravel(u, v);
                if (d <= maxL) {
                    maxT = std::max(maxT, d);
                }
            }
        }
        invMaxTravel = 1.0 / static_cast<double>(maxT);
        invMaxTimeSpan = 1.0 / static_cast<double>(maxL);
    }

    std::vector<uint8_t> markRemove(m, 0);
    std::vector<int> chosenSeeds;
    chosenSeeds.reserve(k);

    const int firstPos = static_cast<int>(rng() % static_cast<uint32_t>(m));
    markRemove[firstPos] = 1;
    chosenSeeds.push_back(sol.route[firstPos]);

    std::uniform_real_distribution<double> uni01(0.0, 1.0);
    std::vector<std::pair<double, int>> scored;
    scored.reserve(m);

    for (int step = 1; step < k; step++) {
        const int anchor = chosenSeeds[rng() % chosenSeeds.size()];
        const auto &cA = prob.customers[anchor];
        scored.clear();

        for (int idx = 0; idx < m; idx++) {
            if (markRemove[idx]) continue;
            const int v = sol.route[idx];
            const auto &cV = prob.customers[v];

            const double distTerm = 0.5 * static_cast<double>(prob.getTravel(anchor, v) + prob.getTravel(v, anchor)) * invMaxTravel;
            const double timeTerm = static_cast<double>(std::abs(cA.e - cV.e) + std::abs(cA.l - cV.l)) * invMaxTimeSpan;
            const double relatedness = 0.6 * distTerm + 0.4 * timeTerm;
            scored.push_back({relatedness, idx});
        }

        if (scored.empty()) break;
        const double r = uni01(rng);
        int rank = static_cast<int>(std::pow(r, 4.0) * static_cast<double>(scored.size()));
        rank = std::clamp(rank, 0, static_cast<int>(scored.size()) - 1);

        std::nth_element(scored.begin(), scored.begin() + rank, scored.end());
        const int pickedPos = scored[rank].second;
        markRemove[pickedPos] = 1;
        chosenSeeds.push_back(sol.route[pickedPos]);
    }

    int firstRemovedPos = m;
    std::vector<int> newRoute;
    newRoute.reserve(m - k);
    for (int idx = 0; idx < m; idx++) {
        if (markRemove[idx]) {
            firstRemovedPos = std::min(firstRemovedPos, idx);
            removed.push_back(sol.route[idx]);
        } else {
            newRoute.push_back(sol.route[idx]);
        }
    }

    sol.route = std::move(newRoute);
    updatePartialFinish(prob, sol, std::min(firstRemovedPos, static_cast<int>(sol.route.size())));
    recomputeTotalTravelCost(prob, sol);
}

void EliteEdgeRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    const int m = static_cast<int>(sol.route.size());
    const int k = std::min(removeCount, m);
    if (k <= 0) return;

    const Solution *refSol = nullptr;
    if (elitePool != nullptr && !elitePool->empty()) {
        const auto &entries = elitePool->entries();
        const size_t poolSz = entries.size();
        const size_t startIdx = static_cast<size_t>(rng() % static_cast<uint32_t>(poolSz));
        for (size_t offset = 0; offset < poolSz; offset++) {
            const Solution &candRef = entries[(startIdx + offset) % poolSz];
            if (static_cast<int>(candRef.route.size()) == prob.n && candRef.route != sol.route) {
                refSol = &candRef;
                break;
            }
        }
    }

    std::vector<int> elitePred;
    std::vector<int> eliteSucc;
    if (refSol != nullptr) {
        elitePred.assign(prob.n + 1, -1);
        eliteSucc.assign(prob.n + 1, -1);
        int prev = 0;
        for (int node : refSol->route) {
            if (node >= 1 && node <= prob.n) {
                elitePred[node] = prev;
                if (prev >= 0 && prev <= prob.n) {
                    eliteSucc[prev] = node;
                }
                prev = node;
            }
        }
    }

    const int64_t avgEdgeScale = std::max<int64_t>(50, sol.travelCost / std::max(1, m));
    const uint32_t noiseMod = static_cast<uint32_t>(std::max<int64_t>(10, avgEdgeScale / 2));

    std::vector<std::pair<int64_t, int>> scored;
    scored.reserve(m);

    for (int i = 0; i < m; i++) {
        const int u = sol.route[i];
        const int prev = (i == 0) ? 0 : sol.route[i - 1];
        const int next = (i + 1 < m) ? sol.route[i + 1] : -1;

        const int64_t detour = (i == m - 1)
            ? static_cast<int64_t>(prob.getTravel(prev, u))
            : (static_cast<int64_t>(prob.getTravel(prev, u))
               + prob.getTravel(u, next)
               - prob.getTravel(prev, next));

        int diffEdges = 0;
        if (refSol != nullptr && u >= 1 && u <= prob.n) {
            if (elitePred[u] != prev) diffEdges++;
            if (eliteSucc[u] != next) diffEdges++;
        }

        const int64_t noise = static_cast<int64_t>(rng() % noiseMod);
        const int64_t score = static_cast<int64_t>(diffEdges) * (avgEdgeScale * 4)
                            + std::max<int64_t>(0, detour)
                            + noise;
        scored.push_back({score, i});
    }

    std::partial_sort(scored.begin(), scored.begin() + k, scored.end(), std::greater<>());

    std::vector<uint8_t> markRemove(m, 0);
    for (int i = 0; i < k; i++) {
        markRemove[scored[i].second] = 1;
    }

    int firstRemovedPos = m;
    std::vector<int> newRoute;
    newRoute.reserve(m - k);
    for (int idx = 0; idx < m; idx++) {
        if (markRemove[idx]) {
            firstRemovedPos = std::min(firstRemovedPos, idx);
            removed.push_back(sol.route[idx]);
        } else {
            newRoute.push_back(sol.route[idx]);
        }
    }

    sol.route = std::move(newRoute);
    updatePartialFinish(prob, sol, std::min(firstRemovedPos, static_cast<int>(sol.route.size())));
    recomputeTotalTravelCost(prob, sol);
}

void WaitingTimeRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    const int m = static_cast<int>(sol.route.size());
    const int k = std::min(removeCount, m);
    if (k <= 0) return;

    if (static_cast<int>(sol.finishTime.size()) != m) {
        updatePartialFinish(prob, sol, 0);
    }

    const uint32_t noiseMod = static_cast<uint32_t>(std::max<int64_t>(15, sol.travelCost / std::max(1, m * 2)));
    std::vector<std::pair<int64_t, int>> scored;
    scored.reserve(m);

    for (int i = 0; i < m; i++) {
        const int u = sol.route[i];
        const int prev = (i == 0) ? 0 : sol.route[i - 1];
        const int64_t prevFinish = (i == 0) ? 0 : sol.finishTime[i - 1];
        const int64_t arrivalU = prevFinish + prob.getTravel(prev, u);
        const int64_t waitBeforeU = std::max<int64_t>(0, static_cast<int64_t>(prob.customers[u].e) - arrivalU);

        int64_t waitAtNext = 0;
        int64_t detour = 0;
        if (i + 1 < m) {
            const int next = sol.route[i + 1];
            const int64_t arrNext = sol.finishTime[i] + prob.getTravel(u, next);
            waitAtNext = std::max<int64_t>(0, static_cast<int64_t>(prob.customers[next].e) - arrNext);
            detour = static_cast<int64_t>(prob.getTravel(prev, u))
                   + prob.getTravel(u, next)
                   - prob.getTravel(prev, next);
        } else {
            detour = prob.getTravel(prev, u);
        }

        const int64_t noise = static_cast<int64_t>(rng() % noiseMod);
        const int64_t score = waitBeforeU * 2 + waitAtNext + std::max<int64_t>(0, detour) + noise;
        scored.push_back({score, i});
    }

    std::partial_sort(scored.begin(), scored.begin() + k, scored.end(), std::greater<>());

    std::vector<uint8_t> markRemove(m, 0);
    for (int i = 0; i < k; i++) {
        markRemove[scored[i].second] = 1;
    }

    int firstRemovedPos = m;
    std::vector<int> newRoute;
    newRoute.reserve(m - k);
    for (int idx = 0; idx < m; idx++) {
        if (markRemove[idx]) {
            firstRemovedPos = std::min(firstRemovedPos, idx);
            removed.push_back(sol.route[idx]);
        } else {
            newRoute.push_back(sol.route[idx]);
        }
    }

    sol.route = std::move(newRoute);
    updatePartialFinish(prob, sol, std::min(firstRemovedPos, static_cast<int>(sol.route.size())));
    recomputeTotalTravelCost(prob, sol);
}

void GreedyInsertion::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    (void)removeCount;
    bool preserveSlack = (rng() % 2 == 0);
    uint32_t noiseSeed = 0;
    const int64_t noiseAmp = sampleRepairNoiseAmp(sol, rng, noiseSeed);

    const uint32_t orderChoice = rng() % 3;
    if (orderChoice == 0) {
        std::sort(removed.begin(), removed.end(), [&](int a, int b) {
            return prob.customers[a].l < prob.customers[b].l;
        });
    } else if (orderChoice == 1) {
        std::shuffle(removed.begin(), removed.end(), rng);
    }

    std::vector<int64_t> maxLatestStart;
    computeMaxLatestStart(prob, sol, maxLatestStart);

    std::vector<int> uninserted;
    for (int u : removed) {
        InsertionCandidate cand = evaluateInsertionsForNode(prob, sol, maxLatestStart, u, preserveSlack, false, noiseAmp, noiseSeed);
        if (cand.bestPos != -1) {
            sol.route.insert(sol.route.begin() + cand.bestPos, u);
            updatePartialFinish(prob, sol, cand.bestPos);
            computeMaxLatestStart(prob, sol, maxLatestStart);
        } else {
            uninserted.push_back(u);
        }
    }
    recomputeTotalTravelCost(prob, sol);
    removed = std::move(uninserted);
}

void TwoRegretInsertion::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    (void)removeCount;
    bool preserveSlack = (rng() % 2 == 0);
    uint32_t noiseSeed = 0;
    const int64_t noiseAmp = sampleRepairNoiseAmp(sol, rng, noiseSeed);
    std::vector<int> pool = std::move(removed);
    removed.clear();

    std::vector<int64_t> maxLatestStart;
    computeMaxLatestStart(prob, sol, maxLatestStart);

    while (!pool.empty()) {
        int bestIdx = -1;
        int bestPos = -1;
        int64_t maxRegret = std::numeric_limits<int64_t>::lowest();
        int64_t bestPrimaryScore = std::numeric_limits<int64_t>::max();

        for (int i = 0; i < static_cast<int>(pool.size()); i++) {
            int u = pool[i];
            InsertionCandidate cand = evaluateInsertionsForNode(prob, sol, maxLatestStart, u, preserveSlack, false, noiseAmp, noiseSeed);
            if (cand.bestPos == -1) continue;

            int64_t regret = (cand.secondScore == std::numeric_limits<int64_t>::max())
                ? (1000000000000LL - cand.bestScore)
                : (cand.secondScore - cand.bestScore);

            if (regret > maxRegret || (regret == maxRegret && cand.bestScore < bestPrimaryScore)) {
                maxRegret = regret;
                bestPrimaryScore = cand.bestScore;
                bestIdx = i;
                bestPos = cand.bestPos;
            }
        }

        if (bestIdx == -1) {
            removed.insert(removed.end(), pool.begin(), pool.end());
            break;
        }

        int chosenU = pool[bestIdx];
        pool.erase(pool.begin() + bestIdx);
        sol.route.insert(sol.route.begin() + bestPos, chosenU);
        updatePartialFinish(prob, sol, bestPos);
        computeMaxLatestStart(prob, sol, maxLatestStart);
    }
    recomputeTotalTravelCost(prob, sol);
}

void ThreeRegretInsertion::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    (void)removeCount;
    bool preserveSlack = (rng() % 2 == 0);
    uint32_t noiseSeed = 0;
    const int64_t noiseAmp = sampleRepairNoiseAmp(sol, rng, noiseSeed);
    std::vector<int> pool = std::move(removed);
    removed.clear();

    std::vector<int64_t> maxLatestStart;
    computeMaxLatestStart(prob, sol, maxLatestStart);

    while (!pool.empty()) {
        int bestIdx = -1;
        int bestPos = -1;
        int64_t maxRegret = std::numeric_limits<int64_t>::lowest();
        int64_t bestPrimaryScore = std::numeric_limits<int64_t>::max();

        for (int i = 0; i < static_cast<int>(pool.size()); i++) {
            int u = pool[i];
            InsertionCandidate cand = evaluateInsertionsForNode(prob, sol, maxLatestStart, u, preserveSlack, true, noiseAmp, noiseSeed);
            if (cand.bestPos == -1) continue;

            const int64_t gap2 = (cand.secondScore == std::numeric_limits<int64_t>::max())
                ? (1000000000000LL - cand.bestScore)
                : (cand.secondScore - cand.bestScore);
            const int64_t gap3 = (cand.thirdScore == std::numeric_limits<int64_t>::max())
                ? (1000000000000LL - cand.bestScore)
                : (cand.thirdScore - cand.bestScore);
            const int64_t regret = gap2 + gap3;

            if (regret > maxRegret || (regret == maxRegret && cand.bestScore < bestPrimaryScore)) {
                maxRegret = regret;
                bestPrimaryScore = cand.bestScore;
                bestIdx = i;
                bestPos = cand.bestPos;
            }
        }

        if (bestIdx == -1) {
            removed.insert(removed.end(), pool.begin(), pool.end());
            break;
        }

        int chosenU = pool[bestIdx];
        pool.erase(pool.begin() + bestIdx);
        sol.route.insert(sol.route.begin() + bestPos, chosenU);
        updatePartialFinish(prob, sol, bestPos);
        computeMaxLatestStart(prob, sol, maxLatestStart);
    }
    recomputeTotalTravelCost(prob, sol);
}

ALNS::ALNS(const Problem &prob, const SolverConfig &cfg, std::string logPath)
    : prob(prob),
      cfg(cfg),
      currentSol(prob.n),
      bestSol(prob.n),
      elitePool(cfg.elitePoolSize),
      rng(cfg.seed),
      logFilePath(std::move(logPath)) {
    if (cfg.enableRandomRemoval) {
        addDestroy(std::make_unique<RandomRemoval>());
    }
    if (cfg.enableWorstRemoval) {
        addDestroy(std::make_unique<WorstRemoval>());
    }
    if (cfg.enableSegmentRemoval) {
        addDestroy(std::make_unique<SegmentRemoval>());
    }
    if (cfg.enableRelatedRemoval) {
        addDestroy(std::make_unique<RelatedRemoval>());
    }
    if (cfg.enableEliteEdgeRemoval && cfg.useElitePool) {
        addDestroy(std::make_unique<EliteEdgeRemoval>(&elitePool));
    }
    if (cfg.enableWaitingRemoval) {
        addDestroy(std::make_unique<WaitingTimeRemoval>());
    }
    if (destroyOperators.empty()) {
        addDestroy(std::make_unique<RandomRemoval>());
    }

    if (cfg.enableGreedyInsertion) {
        addRepair(std::make_unique<GreedyInsertion>());
    }
    if (cfg.enableTwoRegret) {
        addRepair(std::make_unique<TwoRegretInsertion>());
    }
    if (cfg.enableThreeRegret) {
        addRepair(std::make_unique<ThreeRegretInsertion>());
    }
    if (repairOperators.empty()) {
        addRepair(std::make_unique<GreedyInsertion>());
    }
}

ElitePool::ElitePool(int capacity) : capacity_(std::max(1, capacity)) {
    entries_.reserve(capacity_);
}

void ElitePool::setCapacity(int capacity) {
    capacity_ = std::max(1, capacity);
    if (static_cast<int>(entries_.size()) > capacity_) {
        entries_.erase(entries_.begin(), entries_.begin() + (static_cast<int>(entries_.size()) - capacity_));
    }
}

bool ElitePool::hasHigherCost(const Solution &a, const Solution &b) noexcept {
    if (a.travelCost != b.travelCost) {
        return a.travelCost > b.travelCost;
    }
    return a.completionTime > b.completionTime;
}

bool ElitePool::tryInsert(const Solution &sol) {
    if (!sol.feasible || capacity_ <= 0) return false;

    if (static_cast<int>(entries_.size()) >= capacity_ && !hasHigherCost(entries_.front(), sol)) {
        return false;
    }

    for (const auto &existing : entries_) {
        if (existing.travelCost == sol.travelCost && existing.route == sol.route) {
            return false;
        }
    }

    if (static_cast<int>(entries_.size()) >= capacity_) {
        entries_.erase(entries_.begin());
    }

    auto pos = std::lower_bound(entries_.begin(), entries_.end(), sol, hasHigherCost);
    entries_.insert(pos, sol);
    return true;
}

const Solution &ElitePool::sample(std::mt19937 &rng) const {
    const int idx = static_cast<int>(rng() % static_cast<uint32_t>(entries_.size()));
    return entries_[idx];
}

int ALNS::selectDestroyOperator() {
    double totalWeight = 0.0;
    for (const auto &op : destroyOperators) totalWeight += op->weight;
    std::uniform_real_distribution<double> dist(0.0, totalWeight);
    double r = dist(rng);
    double acc = 0.0;
    for (int i = 0; i < static_cast<int>(destroyOperators.size()); i++) {
        acc += destroyOperators[i]->weight;
        if (r <= acc) return i;
    }
    return static_cast<int>(destroyOperators.size()) - 1;
}

int ALNS::selectRepairOperator() {
    double totalWeight = 0.0;
    for (const auto &op : repairOperators) totalWeight += op->weight;
    std::uniform_real_distribution<double> dist(0.0, totalWeight);
    double r = dist(rng);
    double acc = 0.0;
    for (int i = 0; i < static_cast<int>(repairOperators.size()); i++) {
        acc += repairOperators[i]->weight;
        if (r <= acc) return i;
    }
    return static_cast<int>(repairOperators.size()) - 1;
}

void ALNS::updateWeights(double reactionFactor) {
    for (auto &op : destroyOperators) {
        if (op->periodUses > 0) {
            op->weight = (1.0 - reactionFactor) * op->weight + reactionFactor * (op->periodScore / op->periodUses);
            op->weight = std::max(0.1, op->weight);
        }
        op->periodScore = 0.0;
        op->periodUses = 0;
    }
    for (auto &op : repairOperators) {
        if (op->periodUses > 0) {
            op->weight = (1.0 - reactionFactor) * op->weight + reactionFactor * (op->periodScore / op->periodUses);
            op->weight = std::max(0.1, op->weight);
        }
        op->periodScore = 0.0;
        op->periodUses = 0;
    }
}

Solution ALNS::solve() {
    Timer timer;
    std::ofstream logOut;
    if (!logFilePath.empty()) {
        logOut.open(logFilePath);
    }

    LocalSearchEngine lsEngine(prob, std::max(30, cfg.candidateListSize * 2));

    const double maxInitBudget = std::clamp(cfg.timeLimitSec * 0.15, 0.02, 0.35);
    currentSol = buildInitialSolution(prob, cfg.seed, maxInitBudget);
    std::vector<int> uninserted;

    int64_t rawInitCost = currentSol.feasible ? currentSol.travelCost : -1;
    double timeToBestSec = 0.0;
    int bestIter = 0;

    if (currentSol.feasible) {
        if (cfg.useLocalSearch && !timer.isTimeUp(cfg.timeLimitSec)) {
            lsEngine.runVND(currentSol, rng, timer, cfg.timeLimitSec);
        }
        bestSol = currentSol;
        timeToBestSec = timer.elapsedSeconds();
        if (cfg.useElitePool) {
            elitePool.tryInsert(currentSol);
        }
        if (logOut.is_open()) {
            logOut << "#iter = 0 | obj = " << bestSol.travelCost
                   << " | raw_init = " << rawInitCost
                   << " | completion = " << bestSol.completionTime
                   << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                   << "s | op = Initial Heuristic" << (cfg.useLocalSearch ? " + VND\n" : "\n");
        }
    } else {
        currentSol.route.clear();
        currentSol.finishTime.clear();
        uninserted.resize(prob.n);
        std::iota(uninserted.begin(), uninserted.end(), 1);
        std::sort(uninserted.begin(), uninserted.end(), [&](int a, int b) {
            return prob.customers[a].l < prob.customers[b].l;
        });
        repairOperators[0]->apply(currentSol, prob, uninserted, 0, rng);
        if (uninserted.empty() && currentSol.feasible) {
            rawInitCost = currentSol.travelCost;
            if (cfg.useLocalSearch && !timer.isTimeUp(cfg.timeLimitSec)) {
                lsEngine.runVND(currentSol, rng, timer, cfg.timeLimitSec);
            }
            bestSol = currentSol;
            timeToBestSec = timer.elapsedSeconds();
            if (cfg.useElitePool) {
                elitePool.tryInsert(currentSol);
            }
        }
        if (logOut.is_open()) {
            logOut << "#iter = 0 | obj = " << (bestSol.feasible ? std::to_string(bestSol.travelCost) : "INFEASIBLE(" + std::to_string(currentSol.route.size()) + "/" + std::to_string(prob.n) + ")")
                   << " | time = " << std::fixed << std::setprecision(4) << timer.elapsedSeconds()
                   << "s | op = Partial Initialization\n";
        }
    }

    int n = prob.n;
    if (n <= 1) {
        if (bestSol.feasible) {
            evaluateSolution(prob, bestSol, true);
        }
        return bestSol;
    }
    int minRem = std::clamp(static_cast<int>(n * cfg.minDestroyRatio), 2, 12);
    int maxRem = std::max(minRem, std::min(45, static_cast<int>(n * cfg.maxDestroyRatio)));
    std::uniform_int_distribution<int> remDist(minRem, maxRem);
    std::uniform_real_distribution<double> probDist(0.0, 1.0);

    const int stagnationLimit = std::clamp(500000 / std::max(20, n), 350, 3000);
    int itersSinceBest = 0;
    int totalRestarts = 0;
    int eliteRestarts = 0;

    double temp = bestSol.feasible
        ? std::max(5.0, static_cast<double>(bestSol.travelCost) * 0.025)
        : cfg.initialTemp;
    int iter = 0;

    while (!timer.isTimeUp(cfg.timeLimitSec)) {
        iter++;

        if (bestSol.feasible && itersSinceBest >= stagnationLimit && !timer.isTimeUp(cfg.timeLimitSec)) {
            itersSinceBest = 0;
            totalRestarts++;
            temp = std::max(2.0, static_cast<double>(bestSol.travelCost) * 0.008);

            if (cfg.useElitePool && !elitePool.empty() && probDist(rng) < cfg.eliteRestartProb) {
                currentSol = elitePool.sample(rng);
                uninserted.clear();
                eliteRestarts++;
            } else if (n <= 250 && (totalRestarts % 3 == 0)) {
                uint32_t restartSeed = rng();
                if (restartSeed == 0) restartSeed = static_cast<uint32_t>(iter + 1);

                Solution freshSol = (totalRestarts % 2 == 0)
                    ? greedyInsertion(prob, restartSeed)
                    : nearestFeasibleNeighbor(prob, restartSeed);

                if (freshSol.feasible) {
                    if (cfg.useLocalSearch && !timer.isTimeUp(cfg.timeLimitSec)) {
                        lsEngine.runVND(freshSol, rng, timer, cfg.timeLimitSec);
                    }
                    if (cfg.useElitePool) {
                        elitePool.tryInsert(freshSol);
                    }
                    if (freshSol.travelCost < bestSol.travelCost) {
                        bestSol = freshSol;
                        timeToBestSec = timer.elapsedSeconds();
                        bestIter = iter;
                        if (logOut.is_open()) {
                            logOut << "#iter = " << iter
                                   << " | obj = " << bestSol.travelCost
                                   << " | completion = " << bestSol.completionTime
                                   << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                                   << "s | op = Diversified Restart + VND\n";
                        }
                    }
                    currentSol = std::move(freshSol);
                    uninserted.clear();
                }
            } else {
                Solution kicked = (!cfg.useElitePool || elitePool.empty()) ? bestSol : elitePool.entries().back();
                std::vector<int> kickRemoved;
                int kickCount = std::max(4, std::min(65, n / 4));
                destroyOperators[0]->apply(kicked, prob, kickRemoved, kickCount, rng);
                repairOperators[repairOperators.size() > 1 ? 1 : 0]->apply(kicked, prob, kickRemoved, kickCount, rng);
                if (kickRemoved.empty()) {
                    kicked.feasible = true;
                    if (cfg.useLocalSearch && !timer.isTimeUp(cfg.timeLimitSec)) {
                        lsEngine.runVND(kicked, rng, timer, cfg.timeLimitSec);
                    }
                    if (cfg.useElitePool) {
                        elitePool.tryInsert(kicked);
                    }
                    if (kicked.travelCost < bestSol.travelCost) {
                        bestSol = kicked;
                        timeToBestSec = timer.elapsedSeconds();
                        bestIter = iter;
                        if (logOut.is_open()) {
                            logOut << "#iter = " << iter
                                   << " | obj = " << bestSol.travelCost
                                   << " | completion = " << bestSol.completionTime
                                   << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                                   << "s | op = Perturbation Restart + VND\n";
                        }
                    }
                    currentSol = std::move(kicked);
                    uninserted.clear();
                }
            }
        }

        int dIdx = selectDestroyOperator();
        int rIdx = selectRepairOperator();
        int q = remDist(rng);

        Solution candSol = currentSol;
        std::vector<int> candRemoved = uninserted;

        destroyOperators[dIdx]->apply(candSol, prob, candRemoved, q, rng);
        repairOperators[rIdx]->apply(candSol, prob, candRemoved, q, rng);

        double reward = 0.0;
        bool isNewBest = false;

        if (!bestSol.feasible) {
            if (candRemoved.empty()) {
                evaluateSolution(prob, candSol, true);
                if (candSol.feasible) {
                    if (cfg.useLocalSearch && !timer.isTimeUp(cfg.timeLimitSec)) {
                        lsEngine.runVND(candSol, rng, timer, cfg.timeLimitSec);
                    }
                    if (cfg.useElitePool) {
                        elitePool.tryInsert(candSol);
                    }
                    currentSol = candSol;
                    bestSol = candSol;
                    temp = std::max(5.0, static_cast<double>(bestSol.travelCost) * 0.025);
                    uninserted.clear();
                    itersSinceBest = 0;
                    reward = 20.0;
                    isNewBest = true;
                }
            } else if (candRemoved.size() < uninserted.size() ||
                       (candRemoved.size() == uninserted.size() && candSol.travelCost < currentSol.travelCost)) {
                currentSol = std::move(candSol);
                uninserted = std::move(candRemoved);
                reward = 8.0;
            } else if (candRemoved.size() == uninserted.size()) {
                double delta = static_cast<double>(candSol.travelCost - currentSol.travelCost);
                if (probDist(rng) < std::exp(-delta / std::max(1.0, temp))) {
                    currentSol = std::move(candSol);
                    uninserted = std::move(candRemoved);
                    reward = 1.0;
                }
            }
        } else if (candRemoved.empty()) {
            candSol.feasible = true;
            itersSinceBest++;

            if (cfg.useLocalSearch && !timer.isTimeUp(cfg.timeLimitSec)) {
                const bool shouldPolish = (n <= 250)
                    ? (candSol.travelCost <= bestSol.travelCost + std::max<int64_t>(15, bestSol.travelCost / 40))
                    : (candSol.travelCost < currentSol.travelCost ||
                       (iter % 25 == 0 && candSol.travelCost <= bestSol.travelCost + bestSol.travelCost / 100));
                if (shouldPolish) {
                    lsEngine.runVND(candSol, rng, timer, cfg.timeLimitSec);
                }
            }

            if (cfg.useElitePool) {
                elitePool.tryInsert(candSol);
            }

            int64_t delta = candSol.travelCost - currentSol.travelCost;

            if (candSol.travelCost < bestSol.travelCost) {
                bestSol = candSol;
                currentSol = std::move(candSol);
                itersSinceBest = 0;
                reward = 15.0;
                isNewBest = true;
            } else if (delta < 0) {
                currentSol = std::move(candSol);
                reward = 5.0;
            } else if (probDist(rng) < std::exp(-static_cast<double>(delta) / std::max(1.0, temp))) {
                currentSol = std::move(candSol);
                reward = 1.0;
            }
        } else {
            itersSinceBest++;
        }

        destroyOperators[dIdx]->recordUse(reward, isNewBest);
        repairOperators[rIdx]->recordUse(reward, isNewBest);

        if (isNewBest) {
            timeToBestSec = timer.elapsedSeconds();
            bestIter = iter;
            if (logOut.is_open()) {
                logOut << "#iter = " << iter
                       << " | obj = " << bestSol.travelCost
                       << " | completion = " << bestSol.completionTime
                       << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                       << "s | op = " << destroyOperators[dIdx]->name << " + " << repairOperators[rIdx]->name
                       << (cfg.useLocalSearch ? " + VND\n" : "\n");
            }
        }

        temp = std::max(0.2, temp * cfg.coolingRate);
        if (cfg.useAdaptiveWeights && iter % 50 == 0) {
            updateWeights(0.2);
        }
    }

    if (bestSol.feasible) {
        evaluateSolution(prob, bestSol, true);
    }

    if (logOut.is_open()) {
        logOut << "\n==================== OPERATOR STATISTICS ====================\n";
        logOut << "Total Iterations = " << iter << " | Total Time = " << std::fixed << std::setprecision(4) << timer.elapsedSeconds() << "s\n";
        logOut << "Restarts = " << totalRestarts << " (ElitePool 30% = " << eliteRestarts
               << ", Diversified 70% = " << (totalRestarts - eliteRestarts)
               << ") | ElitePool Size = " << elitePool.size() << "/" << elitePool.capacity() << "\n";
        if (!elitePool.empty()) {
            logOut << "ElitePool Costs (desc) = [";
            const auto &poolEntries = elitePool.entries();
            for (size_t i = 0; i < poolEntries.size(); i++) {
                logOut << poolEntries[i].travelCost << (i + 1 < poolEntries.size() ? ", " : "");
            }
            logOut << "]\n";
        }
        logOut << "Raw Initial Objective = " << (rawInitCost >= 0 ? std::to_string(rawInitCost) : "NOT_FEASIBLE")
               << " | Final Best Objective = " << (bestSol.feasible ? std::to_string(bestSol.travelCost) : "NOT_FEASIBLE")
               << " | Time To Best (TTB) = " << std::fixed << std::setprecision(4) << timeToBestSec
               << "s (iter " << bestIter << ")\n\n";

        logOut << "[Destroy Operators]\n";
        logOut << std::left << std::setw(25) << "Name" << std::setw(12) << "Uses" << std::setw(12) << "BestFound" << std::setw(14) << "TotalScore" << std::setw(12) << "FinalWeight" << "\n";
        logOut << std::string(75, '-') << "\n";
        for (const auto &op : destroyOperators) {
            logOut << std::left << std::setw(25) << op->name
                   << std::setw(12) << op->totalUses
                   << std::setw(12) << op->bestFound
                   << std::fixed << std::setprecision(2) << std::setw(14) << op->totalScore
                   << std::fixed << std::setprecision(4) << std::setw(12) << op->weight << "\n";
        }

        logOut << "\n[Repair Operators]\n";
        logOut << std::left << std::setw(25) << "Name" << std::setw(12) << "Uses" << std::setw(12) << "BestFound" << std::setw(14) << "TotalScore" << std::setw(12) << "FinalWeight" << "\n";
        logOut << std::string(75, '-') << "\n";
        for (const auto &op : repairOperators) {
            logOut << std::left << std::setw(25) << op->name
                   << std::setw(12) << op->totalUses
                   << std::setw(12) << op->bestFound
                   << std::fixed << std::setprecision(2) << std::setw(14) << op->totalScore
                   << std::fixed << std::setprecision(4) << std::setw(12) << op->weight << "\n";
        }
        logOut << "=============================================================\n";
    }

    return bestSol;
}

Solution solveALNS(const Problem &problem, const SolverConfig &cfg, const std::string &logFilePath) {
    ALNS alns(problem, cfg, logFilePath);
    return alns.solve();
}
