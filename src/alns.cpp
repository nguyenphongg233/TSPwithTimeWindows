#include "alns.hpp"
#include "evaluator.hpp"
#include "heuristic.hpp"
#include "local_search.hpp"
#include "time_warp_monoid.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>

namespace {

constexpr int64_t INFEASIBLE_SLACK = -1000000000000000LL;

uint64_t splitMix64(uint64_t x) noexcept {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

int updatePartialFinishEarlyStop(const Problem &prob, Solution &sol, int startIdx) {
    const int m = static_cast<int>(sol.route.size());
    sol.finishTime.resize(static_cast<size_t>(m));
    if (m == 0) {
        sol.completionTime = 0;
        sol.feasible = (prob.n == 0);
        return -1;
    }

    const int start = std::max(0, startIdx);
    int64_t currTime = (start == 0) ? 0 : sol.finishTime[start - 1];
    int prevNode = (start == 0) ? 0 : sol.route[start - 1];
    int lastChanged = start;

    for (int k = start; k < m; k++) {
        const int v = sol.route[k];
        const int64_t arr = currTime + prob.getTravel(prevNode, v);
        const int64_t st = std::max<int64_t>(arr, prob.customers[v].e);
        currTime = st + prob.customers[v].s;
        if (k > startIdx && currTime == sol.finishTime[k]) {
            break;
        }
        sol.finishTime[k] = currTime;
        lastChanged = k;
        prevNode = v;
    }
    sol.completionTime = sol.finishTime.back();
    sol.feasible = (m == prob.n);
    return lastChanged;
}

void updatePartialFinish(const Problem &prob, Solution &sol, int startIdx = 0) {
    const int m = static_cast<int>(sol.route.size());
    sol.finishTime.resize(static_cast<size_t>(m));
    if (m == 0) {
        sol.completionTime = 0;
        sol.feasible = (prob.n == 0);
        return;
    }

    const int start = std::max(0, startIdx);
    int64_t currTime = (start == 0) ? 0 : sol.finishTime[start - 1];
    int prevNode = (start == 0) ? 0 : sol.route[start - 1];

    for (int k = start; k < m; k++) {
        const int v = sol.route[k];
        const int64_t arr = currTime + prob.getTravel(prevNode, v);
        const int64_t st = std::max<int64_t>(arr, prob.customers[v].e);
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

void computeMaxLatestStart(const Problem &prob,
                           const Solution &sol,
                           std::vector<int64_t> &maxLatestStart) {
    const int m = static_cast<int>(sol.route.size());
    maxLatestStart.resize(static_cast<size_t>(m));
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

int updateMaxLatestAfterInsert(const Problem &prob,
                               const Solution &sol,
                               std::vector<int64_t> &maxLatestStart,
                               int insertedPos) {
    const int m = static_cast<int>(sol.route.size());
    if (m == 0) return 0;

    int k = insertedPos;
    if (k == m - 1) {
        const int lastNode = sol.route[m - 1];
        const int64_t lastCap = static_cast<int64_t>(prob.customers[lastNode].l) - prob.customers[lastNode].s;
        maxLatestStart[m - 1] = (prob.customers[lastNode].e <= lastCap) ? lastCap : INFEASIBLE_SLACK;
        k--;
    } else {
        int64_t val = INFEASIBLE_SLACK;
        if (maxLatestStart[k + 1] > INFEASIBLE_SLACK / 2) {
            const int v = sol.route[k];
            const int w = sol.route[k + 1];
            const int64_t ownCap = static_cast<int64_t>(prob.customers[v].l) - prob.customers[v].s;
            const int64_t propCap = maxLatestStart[k + 1] - prob.getTravel(v, w) - prob.customers[v].s;
            const int64_t limitB = std::min(ownCap, propCap);
            if (prob.customers[v].e <= limitB) val = limitB;
        }
        maxLatestStart[k] = val;
        k--;
    }

    int firstChanged = insertedPos;
    for (; k >= 0; k--) {
        int64_t newVal = INFEASIBLE_SLACK;
        if (maxLatestStart[k + 1] > INFEASIBLE_SLACK / 2) {
            const int v = sol.route[k];
            const int w = sol.route[k + 1];
            const int64_t ownCap = static_cast<int64_t>(prob.customers[v].l) - prob.customers[v].s;
            const int64_t propCap = maxLatestStart[k + 1] - prob.getTravel(v, w) - prob.customers[v].s;
            const int64_t limitB = std::min(ownCap, propCap);
            if (prob.customers[v].e <= limitB) newVal = limitB;
        }
        if (newVal == maxLatestStart[k]) {
            break;
        }
        maxLatestStart[k] = newVal;
        firstChanged = k;
    }
    return firstChanged;
}

struct InsertionCandidate {
    int bestPos = -1;
    int secondPos = -1;
    int thirdPos = -1;
    int64_t bestScore = std::numeric_limits<int64_t>::max();
    int64_t secondScore = std::numeric_limits<int64_t>::max();
    int64_t thirdScore = std::numeric_limits<int64_t>::max();

    void pushSlot(int pos, int64_t score) noexcept {
        if (pos == bestPos || pos == secondPos || pos == thirdPos) return;
        if (score < bestScore) {
            thirdScore = secondScore;
            thirdPos = secondPos;
            secondScore = bestScore;
            secondPos = bestPos;
            bestScore = score;
            bestPos = pos;
        } else if (score < secondScore) {
            thirdScore = secondScore;
            thirdPos = secondPos;
            secondScore = score;
            secondPos = pos;
        } else if (score < thirdScore) {
            thirdScore = score;
            thirdPos = pos;
        }
    }

    void shiftPositionsAfterInsert(int insertedPos) noexcept {
        if (bestPos >= insertedPos) bestPos++;
        if (secondPos >= insertedPos) secondPos++;
        if (thirdPos >= insertedPos) thirdPos++;
    }

    bool hitsInterval(int lo, int hi, bool trackThird) const noexcept {
        if (bestPos >= lo && bestPos <= hi) return true;
        if (secondPos >= lo && secondPos <= hi) return true;
        if (trackThird && thirdPos >= lo && thirdPos <= hi) return true;
        return false;
    }
};

void evaluateSlotRange(const Problem &prob,
                       const Solution &sol,
                       const std::vector<int64_t> &maxLatestStart,
                       int u,
                       int fromPos,
                       int toPos,
                       bool preserveSlack,
                       bool trackThird,
                       int64_t noiseAmp,
                       uint32_t noiseSeed,
                       InsertionCandidate &res) noexcept {
    const int m = static_cast<int>(sol.route.size());
    const int64_t latestStartU = static_cast<int64_t>(prob.customers[u].l) - prob.customers[u].s;
    const uint32_t noiseSpan = (noiseAmp > 0) ? static_cast<uint32_t>(2 * noiseAmp + 1) : 0U;

    const int hi = std::min(m, toPos);
    const int lo = std::max(0, fromPos);

    for (int pos = hi; pos >= lo; pos--) {
        const int prevNode = (pos == 0) ? 0 : sol.route[pos - 1];
        const int64_t prevTime = (pos == 0) ? 0 : sol.finishTime[pos - 1];
        if (prevTime > latestStartU) continue;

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

        res.pushSlot(pos, score);
    }
}

InsertionCandidate evaluateInsertionsForNode(const Problem &prob,
                                             const Solution &sol,
                                             const std::vector<int64_t> &maxLatestStart,
                                             int u,
                                             bool preserveSlack,
                                             bool trackThird,
                                             int64_t noiseAmp,
                                             uint32_t noiseSeed,
                                             const SpatioTemporalGraph *graph,
                                             const std::vector<int> *posInRoute) {
    InsertionCandidate res;
    const int m = static_cast<int>(sol.route.size());
    const int64_t latestStartU = static_cast<int64_t>(prob.customers[u].l) - prob.customers[u].s;
    if (prob.customers[u].e > latestStartU) return res;
    if (m == 0) {
        evaluateSlotRange(prob, sol, maxLatestStart, u, 0, 0, preserveSlack, trackThird, noiseAmp, noiseSeed, res);
        return res;
    }

    auto itMax = std::upper_bound(sol.finishTime.begin(), sol.finishTime.end(), latestStartU);
    const int maxPos = static_cast<int>(itMax - sol.finishTime.begin());

    const int64_t earliestFinU = static_cast<int64_t>(prob.customers[u].e) + prob.customers[u].s;
    auto itMinCap = std::lower_bound(maxLatestStart.begin(), maxLatestStart.end(), earliestFinU);
    const int exactMinPos = static_cast<int>(itMinCap - maxLatestStart.begin());

    if (exactMinPos > maxPos) return res;
    const int minPos = exactMinPos;

    if (m > 1600 && (maxPos - minPos) > 180 && graph != nullptr && posInRoute != nullptr) {
        for (int succ : graph->outCandidates(u)) {
            const int p = (*posInRoute)[succ];
            if (p >= minPos && p <= maxPos) {
                evaluateSlotRange(prob, sol, maxLatestStart, u, p, p, preserveSlack, trackThird, noiseAmp, noiseSeed, res);
            }
        }
        for (int pred : graph->inCandidates(u)) {
            const int p = (pred == 0) ? 0 : ((*posInRoute)[pred] + 1);
            if (pred == 0 || (*posInRoute)[pred] >= 0) {
                if (p >= minPos && p <= maxPos) {
                    evaluateSlotRange(prob, sol, maxLatestStart, u, p, p, preserveSlack, trackThird, noiseAmp, noiseSeed, res);
                }
            }
        }
        const int64_t midT = (static_cast<int64_t>(prob.customers[u].e) + latestStartU) / 2;
        const int midPos = static_cast<int>(std::lower_bound(sol.finishTime.begin(), sol.finishTime.end(), midT) - sol.finishTime.begin());
        evaluateSlotRange(prob, sol, maxLatestStart, u, std::max(minPos, midPos - 36), std::min(maxPos, midPos + 36),
                          preserveSlack, trackThird, noiseAmp, noiseSeed, res);
        evaluateSlotRange(prob, sol, maxLatestStart, u, std::max(minPos, maxPos - 24), maxPos,
                          preserveSlack, trackThird, noiseAmp, noiseSeed, res);
        if (res.bestPos != -1) return res;
    }

    evaluateSlotRange(prob, sol, maxLatestStart, u, minPos, maxPos, preserveSlack, trackThird, noiseAmp, noiseSeed, res);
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

void runIncrementalRegretInsert(Solution &sol,
                                const Problem &prob,
                                std::vector<int> &removed,
                                bool trackThird,
                                const SpatioTemporalGraph *graph,
                                std::mt19937 &rng) {
    if (removed.empty()) return;

    const bool preserveSlack = (rng() % 2 == 0);
    uint32_t noiseSeed = 0;
    const int64_t noiseAmp = sampleRepairNoiseAmp(sol, rng, noiseSeed);
    std::vector<int> pool = std::move(removed);
    removed.clear();

    std::vector<int64_t> maxLatestStart;
    computeMaxLatestStart(prob, sol, maxLatestStart);

    std::vector<int> posInRoute;
    const bool usePosMap = (prob.n > 1600 && graph != nullptr);
    if (usePosMap) {
        posInRoute.assign(static_cast<size_t>(prob.n + 1), -1);
        for (int i = 0; i < static_cast<int>(sol.route.size()); i++) {
            posInRoute[sol.route[i]] = i;
        }
    }

    std::vector<InsertionCandidate> cache(pool.size());
    for (size_t i = 0; i < pool.size(); i++) {
        cache[i] = evaluateInsertionsForNode(prob, sol, maxLatestStart, pool[i],
                                             preserveSlack, trackThird, noiseAmp, noiseSeed,
                                             graph, usePosMap ? &posInRoute : nullptr);
    }

    while (!pool.empty()) {
        int bestIdx = -1;
        int bestPos = -1;
        int64_t maxRegret = std::numeric_limits<int64_t>::min();
        int64_t bestPrimaryScore = std::numeric_limits<int64_t>::max();

        for (int i = 0; i < static_cast<int>(pool.size()); i++) {
            const InsertionCandidate &cand = cache[i];
            if (cand.bestPos == -1) continue;

            int64_t regret = (cand.secondScore == std::numeric_limits<int64_t>::max())
                ? (1000000000000LL - cand.bestScore)
                : (cand.secondScore - cand.bestScore);
            if (trackThird) {
                const int64_t gap3 = (cand.thirdScore == std::numeric_limits<int64_t>::max())
                    ? (1000000000000LL - cand.bestScore)
                    : (cand.thirdScore - cand.bestScore);
                regret += gap3;
            }

            if (bestIdx == -1 || regret > maxRegret || (regret == maxRegret && cand.bestScore < bestPrimaryScore)) {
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

        const int chosenU = pool[bestIdx];
        pool[bestIdx] = pool.back();
        pool.pop_back();
        cache[bestIdx] = cache.back();
        cache.pop_back();

        sol.route.insert(sol.route.begin() + bestPos, chosenU);
        sol.finishTime.insert(sol.finishTime.begin() + bestPos, 0);
        maxLatestStart.insert(maxLatestStart.begin() + bestPos, 0);

        const int changedFwdEnd = updatePartialFinishEarlyStop(prob, sol, bestPos);
        const int changedBwdStart = updateMaxLatestAfterInsert(prob, sol, maxLatestStart, bestPos);

        const int mNew = static_cast<int>(sol.route.size());
        if (usePosMap) {
            for (int k = bestPos; k < mNew; k++) {
                posInRoute[sol.route[k]] = k;
            }
        }

        const int affectedLo = std::max(0, changedBwdStart);
        const int affectedHi = std::min(mNew, changedFwdEnd + 1);
        const int64_t affectedTimeLo = (affectedLo == 0) ? 0 : sol.finishTime[affectedLo - 1];

        for (size_t i = 0; i < pool.size(); i++) {
            const int u = pool[i];
            InsertionCandidate &c = cache[i];

            if (c.bestPos == -1) {
                c = evaluateInsertionsForNode(prob, sol, maxLatestStart, u,
                                              preserveSlack, trackThird, noiseAmp, noiseSeed,
                                              graph, usePosMap ? &posInRoute : nullptr);
                continue;
            }

            c.shiftPositionsAfterInsert(bestPos);
            if (c.hitsInterval(affectedLo, affectedHi, trackThird)) {
                c = evaluateInsertionsForNode(prob, sol, maxLatestStart, u,
                                              preserveSlack, trackThird, noiseAmp, noiseSeed,
                                              graph, usePosMap ? &posInRoute : nullptr);
            } else {
                const int64_t latestStartU = static_cast<int64_t>(prob.customers[u].l) - prob.customers[u].s;
                if (affectedTimeLo <= latestStartU) {
                    evaluateSlotRange(prob, sol, maxLatestStart, u, affectedLo, affectedHi,
                                      preserveSlack, trackThird, noiseAmp, noiseSeed, c);
                }
            }
        }
    }

    recomputeTotalTravelCost(prob, sol);
}

}

void RandomRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    const int m = static_cast<int>(sol.route.size());
    const int k = std::min(removeCount, m);
    if (k <= 0) return;

    std::vector<uint8_t> mark(static_cast<size_t>(m), 0);
    int picked = 0;
    while (picked < k) {
        const int idx = static_cast<int>(rng() % static_cast<uint32_t>(m));
        if (!mark[idx]) {
            mark[idx] = 1;
            picked++;
        }
    }

    int firstRemoved = m;
    std::vector<int> newRoute;
    newRoute.reserve(static_cast<size_t>(m - k));
    for (int i = 0; i < m; i++) {
        if (mark[i]) {
            firstRemoved = std::min(firstRemoved, i);
            removed.push_back(sol.route[i]);
        } else {
            newRoute.push_back(sol.route[i]);
        }
    }
    sol.route = std::move(newRoute);
    updatePartialFinish(prob, sol, std::min(firstRemoved, static_cast<int>(sol.route.size())));
    recomputeTotalTravelCost(prob, sol);
}

void SegmentRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    const int m = static_cast<int>(sol.route.size());
    const int k = std::min(removeCount, m);
    if (k <= 0) return;

    const int startIdx = (m > k) ? static_cast<int>(rng() % static_cast<uint32_t>(m - k + 1)) : 0;
    removed.insert(removed.end(), sol.route.begin() + startIdx, sol.route.begin() + startIdx + k);
    sol.route.erase(sol.route.begin() + startIdx, sol.route.begin() + startIdx + k);
    updatePartialFinish(prob, sol, startIdx);
    recomputeTotalTravelCost(prob, sol);
}

void RelatedRemoval::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    const int m = static_cast<int>(sol.route.size());
    const int k = std::min(removeCount, m);
    if (k <= 0) return;

    if (cachedN != prob.n) {
        cachedN = prob.n;
        int maxL = 1;
        for (int u = 1; u <= prob.n; u++) {
            maxL = std::max(maxL, prob.customers[u].l);
        }
        int maxT = 1;
        const int stride = std::max(1, prob.n / 60);
        for (int u = 0; u <= prob.n; u += stride) {
            for (int v = 1; v <= prob.n; v += stride) {
                if (u == v) continue;
                const int d = prob.getTravel(u, v);
                if (d <= maxL) maxT = std::max(maxT, d);
            }
        }
        invMaxTravel = 1.0 / static_cast<double>(maxT);
        invMaxTimeSpan = 1.0 / static_cast<double>(maxL);
    }

    std::vector<uint8_t> markRemove(static_cast<size_t>(m), 0);
    std::vector<int> chosenPositions;
    chosenPositions.reserve(static_cast<size_t>(k));

    const int firstPos = static_cast<int>(rng() % static_cast<uint32_t>(m));
    markRemove[firstPos] = 1;
    chosenPositions.push_back(firstPos);

    std::uniform_real_distribution<double> uni01(0.0, 1.0);
    std::vector<std::pair<double, int>> scored;
    scored.reserve(static_cast<size_t>(std::min(m, 512)));

    for (int step = 1; step < k; step++) {
        const int anchorPos = chosenPositions[rng() % chosenPositions.size()];
        const int anchor = sol.route[anchorPos];
        const auto &cA = prob.customers[anchor];
        scored.clear();

        const int scanLo = (m > 800) ? std::max(0, anchorPos - 220) : 0;
        const int scanHi = (m > 800) ? std::min(m - 1, anchorPos + 220) : (m - 1);

        for (int idx = scanLo; idx <= scanHi; idx++) {
            if (markRemove[idx]) continue;
            const int v = sol.route[idx];
            const auto &cV = prob.customers[v];

            const double distTerm = 0.5 * static_cast<double>(prob.getTravel(anchor, v) + prob.getTravel(v, anchor)) * invMaxTravel;
            const double timeTerm = static_cast<double>(std::abs(cA.e - cV.e) + std::abs(cA.l - cV.l)) * invMaxTimeSpan;
            const double relatedness = 0.6 * distTerm + 0.4 * timeTerm;
            scored.push_back({relatedness, idx});
        }

        if (scored.empty()) {
            for (int idx = 0; idx < m; idx++) {
                if (!markRemove[idx]) {
                    scored.push_back({1.0, idx});
                    break;
                }
            }
        }
        if (scored.empty()) break;

        const double r = uni01(rng);
        int rank = static_cast<int>(std::pow(r, 4.0) * static_cast<double>(scored.size()));
        rank = std::clamp(rank, 0, static_cast<int>(scored.size()) - 1);

        std::nth_element(scored.begin(), scored.begin() + rank, scored.end());
        const int pickedPos = scored[rank].second;
        markRemove[pickedPos] = 1;
        chosenPositions.push_back(pickedPos);
    }

    int firstRemovedPos = m;
    std::vector<int> newRoute;
    newRoute.reserve(static_cast<size_t>(m - k));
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
        const uint64_t curHash = ElitePool::computeZobristHash(sol.route);
        for (size_t offset = 0; offset < poolSz; offset++) {
            const Solution &candRef = entries[(startIdx + offset) % poolSz];
            if (static_cast<int>(candRef.route.size()) == prob.n &&
                ElitePool::computeZobristHash(candRef.route) != curHash) {
                refSol = &candRef;
                break;
            }
        }
    }

    std::vector<int> elitePred;
    std::vector<int> eliteSucc;
    if (refSol != nullptr) {
        elitePred.assign(static_cast<size_t>(prob.n + 1), -1);
        eliteSucc.assign(static_cast<size_t>(prob.n + 1), -1);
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
    scored.reserve(static_cast<size_t>(m));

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

    std::vector<uint8_t> markRemove(static_cast<size_t>(m), 0);
    for (int i = 0; i < k; i++) {
        markRemove[scored[i].second] = 1;
    }

    int firstRemovedPos = m;
    std::vector<int> newRoute;
    newRoute.reserve(static_cast<size_t>(m - k));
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
    const bool preserveSlack = (rng() % 2 == 0);
    uint32_t noiseSeed = 0;
    const int64_t noiseAmp = sampleRepairNoiseAmp(sol, rng, noiseSeed);

    if (rng() % 3 == 0) {
        std::sort(removed.begin(), removed.end(), [&](int a, int b) {
            return prob.customers[a].l < prob.customers[b].l;
        });
    } else if (rng() % 3 == 1) {
        std::shuffle(removed.begin(), removed.end(), rng);
    }

    std::vector<int64_t> maxLatestStart;
    computeMaxLatestStart(prob, sol, maxLatestStart);

    std::vector<int> posInRoute;
    const bool usePosMap = (prob.n > 1600 && graph != nullptr);
    if (usePosMap) {
        posInRoute.assign(static_cast<size_t>(prob.n + 1), -1);
        for (int i = 0; i < static_cast<int>(sol.route.size()); i++) {
            posInRoute[sol.route[i]] = i;
        }
    }

    std::vector<int> uninserted;
    for (int u : removed) {
        const InsertionCandidate cand = evaluateInsertionsForNode(prob, sol, maxLatestStart, u,
                                                                  preserveSlack, false, noiseAmp, noiseSeed,
                                                                  graph, usePosMap ? &posInRoute : nullptr);
        if (cand.bestPos != -1) {
            sol.route.insert(sol.route.begin() + cand.bestPos, u);
            sol.finishTime.insert(sol.finishTime.begin() + cand.bestPos, 0);
            maxLatestStart.insert(maxLatestStart.begin() + cand.bestPos, 0);
            updatePartialFinishEarlyStop(prob, sol, cand.bestPos);
            updateMaxLatestAfterInsert(prob, sol, maxLatestStart, cand.bestPos);
            if (usePosMap) {
                for (int k = cand.bestPos; k < static_cast<int>(sol.route.size()); k++) {
                    posInRoute[sol.route[k]] = k;
                }
            }
        } else {
            uninserted.push_back(u);
        }
    }
    recomputeTotalTravelCost(prob, sol);
    removed = std::move(uninserted);
}

void TwoRegretInsertion::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    (void)removeCount;
    runIncrementalRegretInsert(sol, prob, removed, false, graph, rng);
}

void ThreeRegretInsertion::apply(Solution &sol, const Problem &prob, std::vector<int> &removed, int removeCount, std::mt19937 &rng) {
    (void)removeCount;
    runIncrementalRegretInsert(sol, prob, removed, true, graph, rng);
}

uint64_t ElitePool::computeZobristHash(const std::vector<int> &route) noexcept {
    uint64_t h = 0;
    int prev = 0;
    for (int u : route) {
        const uint64_t arcKey = (static_cast<uint64_t>(static_cast<uint32_t>(prev)) << 32)
                              | static_cast<uint64_t>(static_cast<uint32_t>(u));
        h ^= splitMix64(arcKey);
        prev = u;
    }
    return h;
}

ElitePool::ElitePool(int capacity) : capacity_(std::max(1, capacity)) {
    entries_.reserve(static_cast<size_t>(capacity_));
    hashes_.reserve(static_cast<size_t>(capacity_));
}

void ElitePool::setCapacity(int capacity) {
    capacity_ = std::max(1, capacity);
    if (static_cast<int>(entries_.size()) > capacity_) {
        const int drop = static_cast<int>(entries_.size()) - capacity_;
        entries_.erase(entries_.begin(), entries_.begin() + drop);
        hashes_.erase(hashes_.begin(), hashes_.begin() + drop);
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

    const uint64_t candHash = computeZobristHash(sol.route);
    for (size_t i = 0; i < entries_.size(); i++) {
        if (hashes_[i] == candHash && entries_[i].travelCost == sol.travelCost && entries_[i].route == sol.route) {
            return false;
        }
    }

    if (static_cast<int>(entries_.size()) >= capacity_) {
        entries_.erase(entries_.begin());
        hashes_.erase(hashes_.begin());
    }

    auto pos = std::lower_bound(entries_.begin(), entries_.end(), sol, hasHigherCost);
    const ptrdiff_t idx = pos - entries_.begin();
    entries_.insert(pos, sol);
    hashes_.insert(hashes_.begin() + idx, candHash);
    return true;
}

const Solution &ElitePool::sample(std::mt19937 &rng) const {
    const int idx = static_cast<int>(rng() % static_cast<uint32_t>(entries_.size()));
    return entries_[idx];
}

bool applyPartitionCrossover(const Problem &prob,
                             const Solution &parentA,
                             const Solution &parentB,
                             Solution &offspringOut) {
    const int n = prob.n;
    if (!parentA.feasible || !parentB.feasible) return false;
    if (static_cast<int>(parentA.route.size()) != n || static_cast<int>(parentB.route.size()) != n || n <= 3) {
        return false;
    }

    uint64_t xorA = 0;
    uint64_t xorB = 0;
    std::vector<int> cuts;
    cuts.reserve(64);
    cuts.push_back(-1);

    for (int k = 0; k < n; k++) {
        const int uA = parentA.route[k];
        const int uB = parentB.route[k];
        xorA ^= splitMix64(static_cast<uint64_t>(uA) * 0x9e3779b185ebca87ULL);
        xorB ^= splitMix64(static_cast<uint64_t>(uB) * 0x9e3779b185ebca87ULL);

        if (xorA == xorB) {
            cuts.push_back(k);
        }
    }

    const int numSegs = static_cast<int>(cuts.size()) - 1;
    if (numSegs <= 1) return false;

    auto summarizeSubpath = [&](const std::vector<int> &r, int lo, int hi) -> BiSegment {
        BiSegment s = BiSegment::fromCustomer(r[lo], prob.customers[r[lo]]);
        for (int k = lo + 1; k <= hi; k++) {
            s = mergeBiSegment(prob, s, BiSegment::fromCustomer(r[k], prob.customers[r[k]]));
        }
        return s;
    };

    struct DPState {
        int64_t finishTime = 0;
        int64_t travelCost = 0;
        int lastNode       = 0;
        int prevStateIdx   = -1;
        uint8_t pickB      = 0;
    };

    std::vector<std::vector<DPState>> layers(static_cast<size_t>(numSegs + 1));
    layers[0].push_back({0, 0, 0, -1, 0});

    for (int s = 0; s < numSegs; s++) {
        const int lo = cuts[s] + 1;
        const int hi = cuts[s + 1];
        bool identical = true;
        for (int k = lo; k <= hi; k++) {
            if (parentA.route[k] != parentB.route[k]) {
                identical = false;
                break;
            }
        }

        const BiSegment segA = summarizeSubpath(parentA.route, lo, hi);
        const BiSegment segB = identical ? segA : summarizeSubpath(parentB.route, lo, hi);

        std::vector<DPState> nextStates;
        nextStates.reserve(layers[s].size() * 2);

        for (int pIdx = 0; pIdx < static_cast<int>(layers[s].size()); pIdx++) {
            const DPState &st = layers[s][pIdx];
            for (int choice = 0; choice < (identical ? 1 : 2); choice++) {
                const BiSegment &seg = (choice == 0) ? segA : segB;
                const int64_t dEntry = prob.getTravel(st.lastNode, seg.first);
                const int64_t arrFirst = st.finishTime + dEntry;
                if (seg.fwd.evalTimeWarp(arrFirst) != 0) continue;

                DPState nxt;
                nxt.finishTime = seg.fwd.evalFinishTime(arrFirst);
                nxt.travelCost = st.travelCost + dEntry + seg.fwd.cost;
                nxt.lastNode = seg.last;
                nxt.prevStateIdx = pIdx;
                nxt.pickB = static_cast<uint8_t>(choice);
                nextStates.push_back(nxt);
            }
        }

        if (nextStates.empty()) return false;

        std::sort(nextStates.begin(), nextStates.end(), [](const DPState &a, const DPState &b) {
            if (a.lastNode != b.lastNode) return a.lastNode < b.lastNode;
            if (a.finishTime != b.finishTime) return a.finishTime < b.finishTime;
            return a.travelCost < b.travelCost;
        });

        std::vector<DPState> pruned;
        pruned.reserve(nextStates.size());
        for (const auto &cand : nextStates) {
            if (!pruned.empty() && pruned.back().lastNode == cand.lastNode &&
                pruned.back().travelCost <= cand.travelCost) {
                continue;
            }
            pruned.push_back(cand);
        }
        if (pruned.size() > 12) {
            std::sort(pruned.begin(), pruned.end(), [](const DPState &a, const DPState &b) {
                if (a.travelCost != b.travelCost) return a.travelCost < b.travelCost;
                return a.finishTime < b.finishTime;
            });
            pruned.resize(12);
        }
        layers[s + 1] = std::move(pruned);
    }

    int bestFinal = 0;
    for (int i = 1; i < static_cast<int>(layers[numSegs].size()); i++) {
        const auto &a = layers[numSegs][i];
        const auto &b = layers[numSegs][bestFinal];
        if (a.travelCost < b.travelCost || (a.travelCost == b.travelCost && a.finishTime < b.finishTime)) {
            bestFinal = i;
        }
    }

    const int64_t bestHybridCost = layers[numSegs][bestFinal].travelCost;
    const int64_t minParentCost = std::min(parentA.travelCost, parentB.travelCost);
    if (bestHybridCost > minParentCost) return false;

    std::vector<uint8_t> choices(static_cast<size_t>(numSegs), 0);
    int curIdx = bestFinal;
    for (int s = numSegs; s >= 1; s--) {
        choices[s - 1] = layers[s][curIdx].pickB;
        curIdx = layers[s][curIdx].prevStateIdx;
    }

    Solution child(n);
    child.route.clear();
    child.route.reserve(static_cast<size_t>(n));
    for (int s = 0; s < numSegs; s++) {
        const auto &src = (choices[s] == 0) ? parentA.route : parentB.route;
        child.route.insert(child.route.end(), src.begin() + cuts[s] + 1, src.begin() + cuts[s + 1] + 1);
    }

    if (child.route == parentA.route || child.route == parentB.route) return false;
    if (!evaluateSolution(prob, child, true)) return false;

    offspringOut = std::move(child);
    return true;
}

ALNS::ALNS(const Problem &prob,
           const SolverConfig &cfg,
           std::string logPath,
           TelemetrySink *telemetry,
           const volatile std::sig_atomic_t *stopFlag)
    : prob(prob),
      cfg(cfg),
      graph(std::make_shared<SpatioTemporalGraph>(prob, std::max(36, cfg.candidateListSize * 2))),
      currentSol(prob.n),
      bestSol(prob.n),
      elitePool(cfg.elitePoolSize),
      rng(cfg.seed),
      logFilePath(std::move(logPath)),
      telemetry(telemetry),
      stopFlag(stopFlag) {
    if (cfg.enableRandomRemoval) {
        addDestroy(std::make_unique<RandomRemoval>());
    }
    if (cfg.enableSegmentRemoval) {
        addDestroy(std::make_unique<SegmentRemoval>());
    }
    if (cfg.enableRelatedRemoval) {
        addDestroy(std::make_unique<RelatedRemoval>(graph.get()));
    }
    if (cfg.enableEliteEdgeRemoval && cfg.useElitePool) {
        addDestroy(std::make_unique<EliteEdgeRemoval>(&elitePool));
    }
    if (destroyOperators.empty()) {
        addDestroy(std::make_unique<RandomRemoval>());
    }

    if (cfg.enableGreedyInsertion) {
        addRepair(std::make_unique<GreedyInsertion>(graph.get()));
    }
    if (cfg.enableTwoRegret) {
        addRepair(std::make_unique<TwoRegretInsertion>(graph.get()));
    }
    if (cfg.enableThreeRegret) {
        addRepair(std::make_unique<ThreeRegretInsertion>(graph.get()));
    }
    if (repairOperators.empty()) {
        addRepair(std::make_unique<GreedyInsertion>(graph.get()));
    }
}

int ALNS::selectDestroyOperator() {
    double totalWeight = 0.0;
    for (const auto &op : destroyOperators) totalWeight += op->weight;
    std::uniform_real_distribution<double> dist(0.0, totalWeight);
    const double r = dist(rng);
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
    const double r = dist(rng);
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

    LocalSearchEngine lsEngine(prob, graph->candidateK(), graph);

    TelemetrySink *activeTelemetry = (telemetry != nullptr && telemetry->isEnabled()) ? telemetry : nullptr;
    auto isStopped = [&]() noexcept -> bool {
        return stopFlag != nullptr && *stopFlag != 0;
    };

    int64_t totalServiceTime = 0;
    for (int i = 1; i <= prob.n; i++) {
        totalServiceTime += prob.customers[i].s;
    }

    BestSolutionSnapshot lastBestSnapshot;
    bool hasBestSnapshot = false;
    auto emitBest = [&](int it,
                        double elapsedMs,
                        const Solution &sol,
                        const std::string &source,
                        const std::string &dOp,
                        const std::string &rOp) {
        if (activeTelemetry == nullptr) return;
        const int64_t waitingTime = sol.completionTime - sol.travelCost - totalServiceTime;
        lastBestSnapshot = activeTelemetry->emitBestSolution(it, elapsedMs, sol, waitingTime, source, dOp, rOp);
        hasBestSnapshot = true;
    };

    if (activeTelemetry != nullptr) {
        std::vector<std::string> destroyNames;
        destroyNames.reserve(destroyOperators.size());
        for (const auto &op : destroyOperators) {
            destroyNames.push_back(op->name);
        }
        std::vector<std::string> repairNames;
        repairNames.reserve(repairOperators.size());
        for (const auto &op : repairOperators) {
            repairNames.push_back(op->name);
        }
        activeTelemetry->emitInit("alns", prob.n, cfg.seed, cfg.timeLimitSec, destroyNames, repairNames, cfg);
    }

    const double maxInitBudget = (prob.n > 1500)
        ? std::min(0.25, cfg.timeLimitSec * 0.05)
        : std::clamp(cfg.timeLimitSec * 0.15, 0.02, 0.40);
    currentSol = buildInitialSolution(prob, cfg.seed, maxInitBudget, graph.get());
    std::vector<int> uninserted;

    int64_t rawInitCost = currentSol.feasible ? currentSol.travelCost : -1;
    double timeToBestSec = 0.0;
    int bestIter = 0;

    if (currentSol.feasible) {
        bool ranInitVnd = false;
        if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
            lsEngine.runVND(currentSol, rng, timer, cfg.timeLimitSec);
            ranInitVnd = true;
        }
        bestSol = currentSol;
        timeToBestSec = timer.elapsedSeconds();
        if (cfg.useElitePool) {
            elitePool.tryInsert(currentSol);
        }
        emitBest(0,
                 timeToBestSec * 1000.0,
                 bestSol,
                 ranInitVnd ? "initial_heuristic_vnd" : "initial_heuristic",
                 "",
                 "");
        if (logOut.is_open()) {
            logOut << "#iter = 0 | obj = " << bestSol.travelCost
                   << " | raw_init = " << rawInitCost
                   << " | completion = " << bestSol.completionTime
                   << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                   << "s | op = Initial Heuristic" << (cfg.useLocalSearch ? " + VND\n" : "\n");
        }
    } else {
        std::vector<int> feasRoute;
        feasRoute.reserve(static_cast<size_t>(prob.n));
        uninserted.clear();
        if (isValidPermutation(prob, currentSol.route)) {
            int64_t curT = 0;
            int prev = 0;
            for (int u : currentSol.route) {
                const int64_t arr = curT + prob.getTravel(prev, u);
                const int64_t fin = std::max<int64_t>(arr, prob.customers[u].e) + prob.customers[u].s;
                if (fin <= prob.customers[u].l) {
                    feasRoute.push_back(u);
                    curT = fin;
                    prev = u;
                } else {
                    uninserted.push_back(u);
                }
            }
            currentSol.route = std::move(feasRoute);
            updatePartialFinish(prob, currentSol, 0);
            recomputeTotalTravelCost(prob, currentSol);
        } else {
            currentSol.route.clear();
            currentSol.finishTime.clear();
            uninserted = graph->urgentOrder();
        }
        repairOperators[0]->apply(currentSol, prob, uninserted, 0, rng);
        if (uninserted.empty() && currentSol.feasible) {
            rawInitCost = currentSol.travelCost;
            if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
                lsEngine.runVND(currentSol, rng, timer, cfg.timeLimitSec);
            }
            bestSol = currentSol;
            timeToBestSec = timer.elapsedSeconds();
            if (cfg.useElitePool) {
                elitePool.tryInsert(currentSol);
            }
            emitBest(0,
                     timeToBestSec * 1000.0,
                     bestSol,
                     "partial_init_repair",
                     "",
                     repairOperators[0]->name);
        }
        if (logOut.is_open()) {
            logOut << "#iter = 0 | obj = " << (bestSol.feasible ? std::to_string(bestSol.travelCost) : "INFEASIBLE(" + std::to_string(currentSol.route.size()) + "/" + std::to_string(prob.n) + ")")
                   << " | time = " << std::fixed << std::setprecision(4) << timer.elapsedSeconds()
                   << "s | op = Partial Initialization\n";
        }
    }

    const int n = prob.n;
    const int minRem = std::clamp(static_cast<int>(n * cfg.minDestroyRatio), 2, 16);
    const int destroyCap = (n > 2000) ? 120 : ((n > 500) ? 75 : 50);
    const int maxRem = std::max(minRem, std::min(destroyCap, static_cast<int>(n * cfg.maxDestroyRatio)));
    std::uniform_int_distribution<int> remDist(minRem, maxRem);
    std::uniform_real_distribution<double> probDist(0.0, 1.0);

    const int stagnationLimit = (n > 2000)
        ? std::clamp(300000 / std::max(100, n), 80, 450)
        : std::clamp(1200000 / std::max(40, n), 450, 3000);
    int itersSinceBest = 0;
    int totalRestarts = 0;
    int eliteRestarts = 0;
    int twpxAttempts = 0;
    int twpxImprovements = 0;

    double temp = bestSol.feasible
        ? std::max(5.0, static_cast<double>(bestSol.travelCost) * 0.025)
        : cfg.initialTemp;
    int iter = 0;

    while (!isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
        iter++;

        bool skipMainStep = false;

        if (bestSol.feasible && itersSinceBest >= stagnationLimit && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
            itersSinceBest = 0;
            totalRestarts++;
            temp = std::max(2.0, static_cast<double>(bestSol.travelCost) * 0.010);

            if (cfg.enablePartitionCrossover && cfg.useElitePool && elitePool.size() >= 2) {
                const auto &poolEntries = elitePool.entries();
                const size_t pAIdx = poolEntries.size() - 1;
                const size_t pBIdx = static_cast<size_t>(rng() % static_cast<uint32_t>(pAIdx));
                const Solution &pA = poolEntries[pAIdx];
                const Solution &pB = poolEntries[pBIdx];
                Solution pxChild(n);
                twpxAttempts++;
                if (applyPartitionCrossover(prob, pA, pB, pxChild)) {
                    if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
                        lsEngine.runVND(pxChild, rng, timer, cfg.timeLimitSec);
                    }
                    if (evaluateSolution(prob, pxChild, true)) {
                        elitePool.tryInsert(pxChild);
                        if (pxChild.travelCost < bestSol.travelCost) {
                            twpxImprovements++;
                            bestSol = pxChild;
                            timeToBestSec = timer.elapsedSeconds();
                            bestIter = iter;
                            emitBest(iter, timeToBestSec * 1000.0, bestSol, "tw_px_restart", "", "");
                            if (logOut.is_open()) {
                                logOut << "#iter = " << iter
                                       << " | obj = " << bestSol.travelCost
                                       << " | completion = " << bestSol.completionTime
                                       << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                                       << "s | op = TW-PX Partition Crossover + VND\n";
                            }
                        }
                        currentSol = std::move(pxChild);
                        uninserted.clear();
                        skipMainStep = true;
                    }
                }
            }

            if (!skipMainStep) {
                if (cfg.useElitePool && !elitePool.empty() && probDist(rng) < cfg.eliteRestartProb) {
                    currentSol = elitePool.sample(rng);
                    uninserted.clear();
                    eliteRestarts++;
                } else {
                    Solution kicked = (!cfg.useElitePool || elitePool.empty()) ? bestSol : elitePool.sample(rng);
                    std::vector<int> kickRemoved;
                    const int kickCount = std::max(6, std::min(130, n / 6));
                    const int kickOpIdx = static_cast<int>(rng() % destroyOperators.size());
                    destroyOperators[kickOpIdx]->apply(kicked, prob, kickRemoved, kickCount, rng);
                    const int kickRepIdx = static_cast<int>(rng() % repairOperators.size());
                    repairOperators[kickRepIdx]->apply(kicked, prob, kickRemoved, kickCount, rng);
                    if (kickRemoved.empty()) {
                        kicked.feasible = true;
                        if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
                            lsEngine.runVND(kicked, rng, timer, cfg.timeLimitSec);
                        }
                        if (evaluateSolution(prob, kicked, true)) {
                            if (cfg.useElitePool) {
                                elitePool.tryInsert(kicked);
                            }
                            if (kicked.travelCost < bestSol.travelCost) {
                                bestSol = kicked;
                                timeToBestSec = timer.elapsedSeconds();
                                bestIter = iter;
                                emitBest(iter,
                                         timeToBestSec * 1000.0,
                                         bestSol,
                                         "perturbation_restart",
                                         destroyOperators[kickOpIdx]->name,
                                         repairOperators[kickRepIdx]->name);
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
            }
        }

        if (!skipMainStep) {
        const int dIdx = selectDestroyOperator();
        const int rIdx = selectRepairOperator();
        const int q = remDist(rng);

        Solution candSol = currentSol;
        std::vector<int> candRemoved;

        if (!bestSol.feasible && !uninserted.empty() && !candSol.route.empty() && (iter % 2 == 0)) {
            const int targetU = uninserted[rng() % uninserted.size()];
            const int mCur = static_cast<int>(candSol.route.size());
            const int64_t targetMid = (static_cast<int64_t>(prob.customers[targetU].e)
                                     + prob.customers[targetU].l) / 2;
            const int centerPos = static_cast<int>(
                std::lower_bound(candSol.finishTime.begin(), candSol.finishTime.end(), targetMid)
                - candSol.finishTime.begin());

            const int ejectSpan = std::min(mCur, std::max(28, q));
            const int winLo = std::clamp(centerPos - ejectSpan / 2 - 4, 0, std::max(0, mCur - ejectSpan));
            const int winHi = std::min(mCur - 1, winLo + ejectSpan - 1);

            const int localEject = std::min(winHi - winLo + 1, 6 + static_cast<int>(rng() % 18));
            std::vector<std::pair<int64_t, int>> blockers;
            blockers.reserve(static_cast<size_t>(winHi - winLo + 1));
            for (int p = winLo; p <= winHi; p++) {
                const int v = candSol.route[p];
                const int prev = (p == 0) ? 0 : candSol.route[p - 1];
                const int64_t det = (p + 1 == mCur)
                    ? prob.getTravel(prev, v)
                    : (prob.getTravel(prev, v) + prob.getTravel(v, candSol.route[p + 1]) - prob.getTravel(prev, candSol.route[p + 1]));
                blockers.push_back({det * 2 + static_cast<int64_t>(rng() % 50), p});
            }
            std::partial_sort(blockers.begin(), blockers.begin() + localEject, blockers.end(), std::greater<>());

            std::vector<uint8_t> markRm(static_cast<size_t>(mCur), 0);
            for (int i = 0; i < localEject; i++) markRm[blockers[i].second] = 1;

            const int64_t tWindowLo = (winLo == 0) ? 0 : candSol.finishTime[winLo - 1];
            const int64_t tWindowHi = candSol.finishTime[winHi] + 2000;

            std::vector<int> localPool;
            std::vector<int> deferredUninserted;
            localPool.reserve(static_cast<size_t>(localEject + 24));
            deferredUninserted.reserve(uninserted.size());

            for (int u : uninserted) {
                if (u == targetU ||
                    (static_cast<int64_t>(prob.customers[u].l) >= tWindowLo &&
                     static_cast<int64_t>(prob.customers[u].e) <= tWindowHi &&
                     static_cast<int>(localPool.size()) < localEject + 20)) {
                    localPool.push_back(u);
                } else {
                    deferredUninserted.push_back(u);
                }
            }

            int firstRm = mCur;
            std::vector<int> nextRoute;
            nextRoute.reserve(static_cast<size_t>(mCur - localEject));
            for (int p = 0; p < mCur; p++) {
                if (markRm[p]) {
                    firstRm = std::min(firstRm, p);
                    localPool.push_back(candSol.route[p]);
                } else {
                    nextRoute.push_back(candSol.route[p]);
                }
            }
            candSol.route = std::move(nextRoute);
            updatePartialFinish(prob, candSol, std::min(firstRm, static_cast<int>(candSol.route.size())));
            recomputeTotalTravelCost(prob, candSol);

            repairOperators[rIdx]->apply(candSol, prob, localPool, localEject, rng);

            candRemoved = std::move(deferredUninserted);
            candRemoved.insert(candRemoved.end(), localPool.begin(), localPool.end());
            if (!candRemoved.empty() && candRemoved.size() < uninserted.size()) {
                repairOperators[0]->apply(candSol, prob, candRemoved, 0, rng);
            }
        } else {
            candRemoved = uninserted;
            destroyOperators[dIdx]->apply(candSol, prob, candRemoved, q, rng);
            repairOperators[rIdx]->apply(candSol, prob, candRemoved, q, rng);
        }

        double reward = 0.0;
        bool isNewBest = false;
        const bool wasInfeasibleBefore = !bestSol.feasible;
        bool improvedByTwPx = false;

        if (!bestSol.feasible) {
            if (candRemoved.empty()) {
                evaluateSolution(prob, candSol, true);
                if (candSol.feasible) {
                    if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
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
                const double delta = static_cast<double>(candSol.travelCost - currentSol.travelCost);
                if (probDist(rng) < std::exp(-delta / std::max(1.0, temp))) {
                    currentSol = std::move(candSol);
                    uninserted = std::move(candRemoved);
                    reward = 1.0;
                }
            }
        } else if (candRemoved.empty()) {
            candSol.feasible = true;
            itersSinceBest++;

            if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
                const bool shouldPolish = (n <= 350)
                    ? (candSol.travelCost <= bestSol.travelCost + std::max<int64_t>(40, bestSol.travelCost / 12))
                    : ((n <= 1500)
                        ? (candSol.travelCost < currentSol.travelCost ||
                           (iter % 15 == 0 && candSol.travelCost <= bestSol.travelCost + bestSol.travelCost / 50))
                        : (candSol.travelCost < currentSol.travelCost || (iter % 8 == 0)));
                if (shouldPolish) {
                    lsEngine.runVND(candSol, rng, timer, cfg.timeLimitSec);
                }
            }

            if (cfg.enablePartitionCrossover && cfg.useElitePool && elitePool.size() >= 2 && (iter % 35 == 0)) {
                const Solution &mate = elitePool.sample(rng);
                Solution pxChild(n);
                twpxAttempts++;
                if (applyPartitionCrossover(prob, candSol, mate, pxChild)) {
                    if (cfg.useLocalSearch && !isStopped() && !timer.isTimeUp(cfg.timeLimitSec)) {
                        lsEngine.runVND(pxChild, rng, timer, cfg.timeLimitSec);
                    }
                    if (pxChild.travelCost < candSol.travelCost) {
                        twpxImprovements++;
                        improvedByTwPx = true;
                        candSol = std::move(pxChild);
                    }
                }
            }

            if (cfg.useElitePool) {
                elitePool.tryInsert(candSol);
            }

            const int64_t delta = candSol.travelCost - currentSol.travelCost;

            if (candSol.travelCost < bestSol.travelCost && evaluateSolution(prob, candSol, true)) {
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
            const std::string bestSource = wasInfeasibleBefore
                ? "feasibility_restoration"
                : (improvedByTwPx ? "alns_tw_px" : "alns_destroy_repair");
            emitBest(iter,
                     timeToBestSec * 1000.0,
                     bestSol,
                     bestSource,
                     destroyOperators[dIdx]->name,
                     repairOperators[rIdx]->name);
            if (logOut.is_open()) {
                logOut << "#iter = " << iter
                       << " | obj = " << bestSol.travelCost
                       << " | completion = " << bestSol.completionTime
                       << " | time = " << std::fixed << std::setprecision(4) << timeToBestSec
                       << "s | op = " << destroyOperators[dIdx]->name << " + " << repairOperators[rIdx]->name
                       << (cfg.useLocalSearch ? " + VND\n" : "\n");
            }
        }
        }

        temp = std::max(0.2, temp * cfg.coolingRate);
        if (cfg.useAdaptiveWeights && iter % 50 == 0) {
            updateWeights(0.2);
        }

        if (activeTelemetry != nullptr && (iter & 31) == 0) {
            const double elapsedMs = timer.elapsedSeconds() * 1000.0;
            if (activeTelemetry->shouldEmitPeriodic(elapsedMs)) {
                std::vector<double> dWeights;
                dWeights.reserve(destroyOperators.size());
                for (const auto &op : destroyOperators) {
                    dWeights.push_back(op->weight);
                }
                std::vector<double> rWeights;
                rWeights.reserve(repairOperators.size());
                for (const auto &op : repairOperators) {
                    rWeights.push_back(op->weight);
                }
                activeTelemetry->emitTelemetry(
                    iter,
                    elapsedMs,
                    bestSol.feasible ? currentSol.travelCost : -1,
                    bestSol.feasible ? bestSol.travelCost : -1,
                    temp,
                    static_cast<int>(uninserted.size()),
                    elitePool.size(),
                    dWeights,
                    rWeights,
                    twpxAttempts,
                    twpxImprovements);
            }
        }
    }

    if (bestSol.feasible) {
        evaluateSolution(prob, bestSol, true);
    }

    if (activeTelemetry != nullptr) {
        const double totalMs = timer.elapsedSeconds() * 1000.0;
        const std::string finalStatus = isStopped()
            ? "cancelled"
            : (bestSol.feasible ? "completed" : "infeasible");
        std::vector<OperatorStatSnapshot> dStats;
        dStats.reserve(destroyOperators.size());
        for (const auto &op : destroyOperators) {
            dStats.push_back({op->name, op->totalUses, op->bestFound, op->totalScore, op->weight});
        }
        std::vector<OperatorStatSnapshot> rStats;
        rStats.reserve(repairOperators.size());
        for (const auto &op : repairOperators) {
            rStats.push_back({op->name, op->totalUses, op->bestFound, op->totalScore, op->weight});
        }
        activeTelemetry->emitSummary(finalStatus,
                                     iter,
                                     totalMs,
                                     timeToBestSec * 1000.0,
                                     bestIter,
                                     bestSol.feasible,
                                     totalRestarts,
                                     eliteRestarts,
                                     elitePool.size(),
                                     dStats,
                                     rStats,
                                     hasBestSnapshot ? &lastBestSnapshot : nullptr);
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

Solution solveALNS(const Problem &problem,
                   const SolverConfig &cfg,
                   const std::string &logFilePath,
                   TelemetrySink *telemetry,
                   const volatile std::sig_atomic_t *stopFlag) {
    ALNS alns(problem, cfg, logFilePath, telemetry, stopFlag);
    return alns.solve();
}
