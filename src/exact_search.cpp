#include "exact_search.hpp"
#include "evaluator.hpp"
#include "heuristic.hpp"
#include "utils.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr int64_t INF_COST = std::numeric_limits<int64_t>::max() / 4;

struct BoundPrecomp {
    int n = 0;
    std::vector<int64_t> minIn;       // minIn[v]  = min_{u != v, u in 0..n} t(u, v) for v in 1..n
    std::vector<int64_t> minOut;      // minOut[u] = min_{v != u, v in 1..n} t(u, v) for u in 0..n
    std::vector<int> deadlineOrder;   // Customers 1..n sorted by l[v] ascending (urgency)
    std::vector<int64_t> spTravel;    // All-pairs shortest travel time (admissible even without triangle inequality)
    bool hasSP = false;

    explicit BoundPrecomp(const Problem &prob, bool computeAllPairsSP = true) : n(prob.n) {
        minIn.assign(n + 1, INF_COST);
        minOut.assign(n + 1, INF_COST);

        for (int v = 1; v <= n; ++v) {
            int64_t bestIn = INF_COST;
            for (int u = 0; u <= n; ++u) {
                if (u == v) continue;
                int64_t c = prob.getTravel(u, v);
                if (c < bestIn) bestIn = c;
            }
            minIn[v] = (bestIn == INF_COST) ? 0 : bestIn;
        }

        for (int u = 0; u <= n; ++u) {
            int64_t bestOut = INF_COST;
            for (int v = 1; v <= n; ++v) {
                if (u == v) continue;
                int64_t c = prob.getTravel(u, v);
                if (c < bestOut) bestOut = c;
            }
            minOut[u] = (bestOut == INF_COST) ? 0 : bestOut;
        }

        deadlineOrder.resize(n);
        std::iota(deadlineOrder.begin(), deadlineOrder.end(), 1);
        std::sort(deadlineOrder.begin(), deadlineOrder.end(), [&](int a, int b) {
            if (prob.customers[a].l != prob.customers[b].l) {
                return prob.customers[a].l < prob.customers[b].l;
            }
            return prob.customers[a].e < prob.customers[b].e;
        });

        if (computeAllPairsSP && n <= 200) {
            const int sz = n + 1;
            spTravel.resize(static_cast<size_t>(sz) * sz);
            for (int u = 0; u < sz; ++u) {
                for (int v = 0; v < sz; ++v) {
                    spTravel[static_cast<size_t>(u) * sz + v] =
                        (u == v) ? 0 : static_cast<int64_t>(prob.getTravel(u, v));
                }
            }
            for (int k = 1; k <= n; ++k) {
                const int64_t sk = prob.customers[k].s;
                for (int u = 0; u < sz; ++u) {
                    int64_t duk = spTravel[static_cast<size_t>(u) * sz + k];
                    for (int v = 1; v < sz; ++v) {
                        int64_t via = duk + sk + spTravel[static_cast<size_t>(k) * sz + v];
                        auto &cell = spTravel[static_cast<size_t>(u) * sz + v];
                        if (via < cell) cell = via;
                    }
                }
            }
            hasSP = true;
        }
    }

    int64_t minTimeTo(int u, int v, const Problem &prob) const noexcept {
        if (hasSP) {
            return spTravel[static_cast<size_t>(u) * (n + 1) + v];
        }
        return prob.getTravel(u, v);
    }
};

// Compute exact arrival & finish time when moving from curNode (at curTime) to nextNode.
// Returns false if time window l[nextNode] is violated.
inline bool stepFeasible(const Problem &prob,
                         int curNode,
                         int64_t curTime,
                         int nextNode,
                         int64_t &outFinish) noexcept {
    const auto &c = prob.customers[nextNode];
    int64_t arr = curTime + prob.getTravel(curNode, nextNode);
    int64_t start = (arr > c.e) ? arr : static_cast<int64_t>(c.e);
    int64_t fin = start + c.s;
    if (fin > c.l) return false;
    outFinish = fin;
    return true;
}

// Compute admissible Open-TSPTW lower bound for remaining unvisited customers in bitmask `mask`
// (bit (v-1) == 1 means customer v is already visited).
inline int64_t computeAdmissibleLB64(int n,
                                     int curNode,
                                     uint64_t mask,
                                     const BoundPrecomp &bp) noexcept {
    int64_t sumIn = 0;
    int64_t sumOut = 0;
    int64_t maxOutU = 0;
    int rem = 0;
    for (int v = 1; v <= n; ++v) {
        if (mask & (uint64_t{1} << (v - 1))) continue;
        ++rem;
        sumIn += bp.minIn[v];
        int64_t mo = bp.minOut[v];
        sumOut += mo;
        if (mo > maxOutU) maxOutU = mo;
    }
    if (rem == 0) return 0;
    int64_t lbOut = bp.minOut[curNode] + sumOut - maxOutU;
    return (sumIn > lbOut) ? sumIn : lbOut;
}

// Check if all unvisited customers in `mask` are still individually reachable from `(curNode, curTime)`.
inline bool lookaheadFeasible64(const Problem &prob,
                                int curNode,
                                int64_t curTime,
                                uint64_t mask,
                                const BoundPrecomp &bp) noexcept {
    for (int v : bp.deadlineOrder) {
        if (mask & (uint64_t{1} << (v - 1))) continue;
        const auto &c = prob.customers[v];
        int64_t arr = curTime + bp.minTimeTo(curNode, v, prob);
        int64_t start = (arr > c.e) ? arr : static_cast<int64_t>(c.e);
        if (start + c.s > c.l) return false;
    }
    return true;
}

} // namespace

// ============================================================================
// Group 1.1: Exact Branch and Bound (DFS)
// ============================================================================
Solution solveBranchAndBound(const Problem &problem,
                             const ExactSearchConfig &cfg,
                             ExactSearchStats *outStats) {
    Timer timer;
    ExactSearchStats stats;
    const int n = problem.n;
    Solution bestSol(n);

    if (n <= 0) {
        bestSol.feasible = true;
        stats.optimal = true;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return bestSol;
    }

    BoundPrecomp bp(problem, n <= 200);

    int64_t bestCost = INF_COST;
    if (cfg.useWarmStart) {
        double initBudget = std::min(0.05, cfg.timeLimitSec * 0.1);
        Solution init = buildInitialSolution(problem, cfg.seed, initBudget);
        if (init.feasible) {
            bestSol = std::move(init);
            bestCost = bestSol.travelCost;
        }
    }

    std::vector<uint8_t> visited(n + 1, 0);
    std::vector<int> curRoute;
    curRoute.reserve(n);

    int64_t totalMinIn = 0;
    int64_t totalMinOut = 0;
    for (int v = 1; v <= n; ++v) {
        totalMinIn += bp.minIn[v];
        totalMinOut += bp.minOut[v];
    }

    bool timedOut = false;
    uint64_t checkCounter = 0;

    auto dfs = [&](auto &&self,
                   int depth,
                   int curNode,
                   int64_t curTime,
                   int64_t curCost,
                   int64_t remMinIn,
                   int64_t remMinOut) -> void {
        if (timedOut) return;
        if ((++checkCounter & 4095ULL) == 0ULL) {
            if (timer.isTimeUp(cfg.timeLimitSec)) {
                timedOut = true;
                return;
            }
        }

        ++stats.nodesVisited;

        if (depth == n) {
            if (curCost < bestCost) {
                bestCost = curCost;
                bestSol.route = curRoute;
                evaluateSolution(problem, bestSol, false);
            }
            return;
        }

        // Compute admissible lower bound: max(lbIn, lbOut)
        int64_t maxOutU = 0;
        for (int v : bp.deadlineOrder) {
            if (visited[v]) continue;
            // Exact admissible lookahead feasibility check using shortest-path time lower bound
            const auto &c = problem.customers[v];
            int64_t arr = bp.hasSP ? (curTime + bp.minTimeTo(curNode, v, problem)) : curTime;
            int64_t start = (arr > c.e) ? arr : static_cast<int64_t>(c.e);
            if (start + c.s > c.l) {
                ++stats.nodesPruned;
                return;
            }
            if (bp.minOut[v] > maxOutU) maxOutU = bp.minOut[v];
        }

        int64_t lbOut = bp.minOut[curNode] + remMinOut - maxOutU;
        int64_t lb = (remMinIn > lbOut) ? remMinIn : lbOut;
        if (curCost + lb >= bestCost) {
            ++stats.nodesPruned;
            return;
        }

        // Gather feasible next customers and order them to find good incumbents early
        struct Cand {
            int node;
            int64_t fin;
            int64_t stepCost;
            int64_t score;
        };
        std::vector<Cand> cands;
        cands.reserve(n - depth);

        for (int v = 1; v <= n; ++v) {
            if (visited[v]) continue;
            int64_t fin = 0;
            if (!stepFeasible(problem, curNode, curTime, v, fin)) {
                ++stats.nodesPruned;
                continue;
            }
            int64_t stepCost = problem.getTravel(curNode, v);
            int64_t nextLbIn = remMinIn - bp.minIn[v];
            if (curCost + stepCost + nextLbIn >= bestCost) {
                ++stats.nodesPruned;
                continue;
            }
            // Branching heuristic: balance travel cost and deadline urgency
            int64_t score = stepCost * 2 + (problem.customers[v].l - fin) / 4;
            cands.push_back({v, fin, stepCost, score});
        }

        std::sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) {
            if (a.score != b.score) return a.score < b.score;
            return a.stepCost < b.stepCost;
        });

        for (const auto &cd : cands) {
            visited[cd.node] = 1;
            curRoute.push_back(cd.node);
            self(self,
                 depth + 1,
                 cd.node,
                 cd.fin,
                 curCost + cd.stepCost,
                 remMinIn - bp.minIn[cd.node],
                 remMinOut - bp.minOut[cd.node]);
            curRoute.pop_back();
            visited[cd.node] = 0;
            if (timedOut) return;
        }
    };

    dfs(dfs, 0, 0, 0, 0, totalMinIn, totalMinOut);

    if (bestSol.feasible) {
        evaluateSolution(problem, bestSol, true);
    }

    stats.timedOut = timedOut;
    stats.optimal = !timedOut;
    stats.elapsedSec = timer.elapsedSeconds();
    if (outStats) *outStats = stats;
    return bestSol;
}

// ============================================================================
// Group 1.2: Exact Dominance Bitmask Dynamic Programming
// ============================================================================
Solution solveDominanceDP(const Problem &problem,
                          const ExactSearchConfig &cfg,
                          ExactSearchStats *outStats) {
    Timer timer;
    ExactSearchStats stats;
    const int n = problem.n;
    Solution bestSol(n);

    if (n <= 0) {
        bestSol.feasible = true;
        stats.optimal = true;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return bestSol;
    }

    if (n > cfg.maxDpN || n > 30) {
        stats.timedOut = true;
        stats.optimal = false;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return bestSol;
    }

    BoundPrecomp bp(problem, n <= 200);

    int64_t upperBound = INF_COST;
    if (cfg.useWarmStart) {
        double initBudget = std::min(0.05, cfg.timeLimitSec * 0.1);
        Solution init = buildInitialSolution(problem, cfg.seed, initBudget);
        if (init.feasible) {
            bestSol = std::move(init);
            upperBound = bestSol.travelCost;
        }
    }

    struct Label {
        int64_t time;
        int64_t cost;
        int32_t parentIdx;
        uint8_t node;
    };

    // Store surviving Pareto labels per layer for exact path reconstruction
    std::vector<std::vector<Label>> layers(n + 1);

    // Map key: (mask << 6) | node -> list of candidate labels for the next layer
    auto makeKey = [](uint32_t mask, int node) noexcept -> uint64_t {
        return (static_cast<uint64_t>(mask) << 6) | static_cast<uint64_t>(node);
    };

    struct StateEntry {
        uint32_t mask;
        uint8_t node;
        int32_t labelStart;
        int32_t labelCount;
    };

    std::vector<StateEntry> curStates;
    // Layer 1: transitions from depot 0
    for (int v = 1; v <= n; ++v) {
        int64_t fin = 0;
        if (!stepFeasible(problem, 0, 0, v, fin)) {
            ++stats.nodesPruned;
            continue;
        }
        uint32_t mask = (uint32_t{1} << (v - 1));
        int64_t cost = problem.getTravel(0, v);
        if (!lookaheadFeasible64(problem, v, fin, mask, bp)) {
            ++stats.nodesPruned;
            continue;
        }
        int64_t lb = computeAdmissibleLB64(n, v, mask, bp);
        if (cost + lb >= upperBound) {
            ++stats.nodesPruned;
            continue;
        }
        int32_t idx = static_cast<int32_t>(layers[1].size());
        layers[1].push_back({fin, cost, -1, static_cast<uint8_t>(v)});
        curStates.push_back({mask, static_cast<uint8_t>(v), idx, 1});
        ++stats.nodesVisited;
    }

    bool timedOut = false;

    for (int layer = 1; layer < n && !curStates.empty(); ++layer) {
        if (timer.isTimeUp(cfg.timeLimitSec)) {
            timedOut = true;
            break;
        }

        std::unordered_map<uint64_t, std::vector<Label>> buckets;
        buckets.reserve(curStates.size() * 2 + 16);

        uint64_t ops = 0;
        for (const auto &st : curStates) {
            if ((++ops & 1023ULL) == 0ULL && timer.isTimeUp(cfg.timeLimitSec)) {
                timedOut = true;
                break;
            }
            for (int v = 1; v <= n; ++v) {
                uint32_t bit = (uint32_t{1} << (v - 1));
                if (st.mask & bit) continue;

                uint32_t nextMask = st.mask | bit;
                int64_t stepCost = problem.getTravel(st.node, v);
                int64_t nextLb = computeAdmissibleLB64(n, v, nextMask, bp);
                uint64_t key = makeKey(nextMask, v);

                for (int32_t li = st.labelStart; li < st.labelStart + st.labelCount; ++li) {
                    const Label &lbl = layers[layer][li];
                    int64_t newCost = lbl.cost + stepCost;
                    if (newCost + nextLb >= upperBound) {
                        ++stats.nodesPruned;
                        continue;
                    }
                    int64_t newFin = 0;
                    if (!stepFeasible(problem, st.node, lbl.time, v, newFin)) {
                        ++stats.nodesPruned;
                        continue;
                    }
                    if (!lookaheadFeasible64(problem, v, newFin, nextMask, bp)) {
                        ++stats.nodesPruned;
                        continue;
                    }
                    buckets[key].push_back({newFin, newCost, li, static_cast<uint8_t>(v)});
                }
            }
        }
        if (timedOut) break;

        // Pareto dominance filtering for each (nextMask, v) bucket
        std::vector<StateEntry> nextStates;
        nextStates.reserve(buckets.size());
        auto &nextLayerLabels = layers[layer + 1];

        for (auto &[key, vec] : buckets) {
            if (vec.empty()) continue;
            std::sort(vec.begin(), vec.end(), [](const Label &a, const Label &b) {
                if (a.time != b.time) return a.time < b.time;
                return a.cost < b.cost;
            });

            int32_t startIdx = static_cast<int32_t>(nextLayerLabels.size());
            int64_t minCostSeen = INF_COST;
            for (const auto &cand : vec) {
                if (cand.cost < minCostSeen) {
                    minCostSeen = cand.cost;
                    nextLayerLabels.push_back(cand);
                    ++stats.nodesVisited;
                } else {
                    ++stats.nodesPruned;
                }
            }
            int32_t count = static_cast<int32_t>(nextLayerLabels.size()) - startIdx;
            if (count > 0) {
                uint32_t nextMask = static_cast<uint32_t>(key >> 6);
                uint8_t node = static_cast<uint8_t>(key & 63ULL);
                nextStates.push_back({nextMask, node, startIdx, count});
            }
        }

        curStates = std::move(nextStates);
    }

    if (!timedOut && !layers[n].empty()) {
        int32_t bestIdx = -1;
        int64_t bestDpCost = upperBound;
        for (int32_t i = 0; i < static_cast<int32_t>(layers[n].size()); ++i) {
            if (layers[n][i].cost < bestDpCost) {
                bestDpCost = layers[n][i].cost;
                bestIdx = i;
            }
        }
        if (bestIdx != -1) {
            std::vector<int> route(n);
            int32_t curIdx = bestIdx;
            for (int layer = n; layer >= 1; --layer) {
                route[layer - 1] = layers[layer][curIdx].node;
                curIdx = layers[layer][curIdx].parentIdx;
            }
            bestSol.route = std::move(route);
            evaluateSolution(problem, bestSol, true);
        }
    }

    stats.timedOut = timedOut;
    stats.optimal = !timedOut;
    stats.elapsedSec = timer.elapsedSeconds();
    if (outStats) *outStats = stats;
    return bestSol;
}

// ============================================================================
// Group 2.1: Best-First A* Search with Admissible Lower Bound & Dominance
// ============================================================================
Solution solveAStar(const Problem &problem,
                    const ExactSearchConfig &cfg,
                    ExactSearchStats *outStats) {
    Timer timer;
    ExactSearchStats stats;
    const int n = problem.n;
    Solution bestSol(n);

    if (n <= 0) {
        bestSol.feasible = true;
        stats.optimal = true;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return bestSol;
    }

    if (n > cfg.maxAStarN || n > 63) {
        stats.timedOut = true;
        stats.optimal = false;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return bestSol;
    }

    BoundPrecomp bp(problem, n <= 200);
    const uint64_t fullMask = (n == 64) ? ~uint64_t{0} : ((uint64_t{1} << n) - 1ULL);

    struct NodeRecord {
        uint64_t mask;
        int64_t time;
        int64_t g;
        int32_t parentIdx;
        uint8_t node;
    };

    struct HeapItem {
        int64_t f;
        int64_t time;
        int32_t id;
        bool operator>(const HeapItem &o) const noexcept {
            if (f != o.f) return f > o.f;
            return time > o.time;
        }
    };

    struct StateKey {
        uint64_t mask;
        uint8_t node;
        bool operator==(const StateKey &o) const noexcept {
            return mask == o.mask && node == o.node;
        }
    };

    struct StateKeyHash {
        size_t operator()(const StateKey &k) const noexcept {
            uint64_t h = k.mask * 11400714819323198485ULL;
            h ^= static_cast<uint64_t>(k.node) * 0x9e3779b97f4a7c15ULL;
            return static_cast<size_t>(h ^ (h >> 32));
        }
    };

    std::vector<NodeRecord> pool;
    pool.reserve(4096);
    std::priority_queue<HeapItem, std::vector<HeapItem>, std::greater<HeapItem>> pq;
    std::unordered_map<StateKey, std::vector<std::pair<int64_t, int64_t>>, StateKeyHash> closedPareto;

    auto isDominated = [&](uint64_t mask, uint8_t node, int64_t time, int64_t g) -> bool {
        auto it = closedPareto.find({mask, node});
        if (it == closedPareto.end()) return false;
        for (const auto &[t, c] : it->second) {
            if (t <= time && c <= g) return true;
        }
        return false;
    };

    auto insertPareto = [&](uint64_t mask, uint8_t node, int64_t time, int64_t g) {
        auto &vec = closedPareto[{mask, node}];
        // Remove any existing entries dominated by (time, g)
        size_t write = 0;
        for (size_t i = 0; i < vec.size(); ++i) {
            if (!(time <= vec[i].first && g <= vec[i].second)) {
                vec[write++] = vec[i];
            }
        }
        vec.resize(write);
        vec.emplace_back(time, g);
    };

    const size_t maxNodes = std::min<size_t>(
        cfg.maxAStarNodes,
        static_cast<size_t>(std::numeric_limits<int32_t>::max()));
    bool timedOut = false;

    // Push initial transitions from depot 0
    for (int v = 1; v <= n; ++v) {
        if (pool.size() >= maxNodes) {
            timedOut = true;
            break;
        }
        int64_t fin = 0;
        if (!stepFeasible(problem, 0, 0, v, fin)) {
            ++stats.nodesPruned;
            continue;
        }
        uint64_t mask = (uint64_t{1} << (v - 1));
        if (!lookaheadFeasible64(problem, v, fin, mask, bp)) {
            ++stats.nodesPruned;
            continue;
        }
        int64_t g = problem.getTravel(0, v);
        int64_t h = computeAdmissibleLB64(n, v, mask, bp);
        int32_t id = static_cast<int32_t>(pool.size());
        pool.push_back({mask, fin, g, -1, static_cast<uint8_t>(v)});
        pq.push({g + h, fin, id});
    }

    bool provedOptimal = false;
    uint64_t checkCounter = 0;

    while (!timedOut && !pq.empty()) {
        if ((++checkCounter & 1023ULL) == 0ULL) {
            if (timer.isTimeUp(cfg.timeLimitSec) || pool.size() >= maxNodes) {
                timedOut = true;
                break;
            }
        }

        HeapItem top = pq.top();
        pq.pop();
        const NodeRecord cur = pool[top.id];

        if (isDominated(cur.mask, cur.node, cur.time, cur.g)) {
            ++stats.nodesPruned;
            continue;
        }
        insertPareto(cur.mask, cur.node, cur.time, cur.g);
        ++stats.nodesVisited;

        if (cur.mask == fullMask) {
            // Admissible h guarantees the first goal popped is globally optimal
            std::vector<int> route;
            route.reserve(n);
            int32_t idx = top.id;
            while (idx != -1) {
                route.push_back(pool[idx].node);
                idx = pool[idx].parentIdx;
            }
            std::reverse(route.begin(), route.end());
            bestSol.route = std::move(route);
            evaluateSolution(problem, bestSol, true);
            provedOptimal = true;
            break;
        }

        for (int v = 1; v <= n; ++v) {
            uint64_t bit = (uint64_t{1} << (v - 1));
            if (cur.mask & bit) continue;

            int64_t fin = 0;
            if (!stepFeasible(problem, cur.node, cur.time, v, fin)) {
                ++stats.nodesPruned;
                continue;
            }
            uint64_t nextMask = cur.mask | bit;
            if (!lookaheadFeasible64(problem, v, fin, nextMask, bp)) {
                ++stats.nodesPruned;
                continue;
            }
            int64_t nextG = cur.g + problem.getTravel(cur.node, v);
            if (isDominated(nextMask, static_cast<uint8_t>(v), fin, nextG)) {
                ++stats.nodesPruned;
                continue;
            }
            int64_t h = computeAdmissibleLB64(n, v, nextMask, bp);
            if (pool.size() >= maxNodes) {
                timedOut = true;
                break;
            }
            int32_t id = static_cast<int32_t>(pool.size());
            pool.push_back({nextMask, fin, nextG, top.id, static_cast<uint8_t>(v)});
            pq.push({nextG + h, fin, id});
        }
        if (timedOut) break;
    }

    if (!timedOut && !provedOptimal) {
        // Exhausted queue without finding any goal -> proved infeasible
        provedOptimal = true;
    }

    stats.timedOut = timedOut;
    stats.optimal = provedOptimal;
    stats.elapsedSec = timer.elapsedSeconds();
    if (outStats) *outStats = stats;
    return bestSol;
}

// ============================================================================
// Group 2.2: Beam Search (Width-Bounded Layered Search, N = 1..1000)
// ============================================================================
Solution solveBeamSearch(const Problem &problem,
                         const ExactSearchConfig &cfg,
                         ExactSearchStats *outStats) {
    Timer timer;
    ExactSearchStats stats;
    const int n = problem.n;
    Solution bestSol(n);

    if (n <= 0) {
        bestSol.feasible = true;
        stats.optimal = true;
        stats.elapsedSec = timer.elapsedSeconds();
        if (outStats) *outStats = stats;
        return bestSol;
    }

    const int W = std::max(1, cfg.beamWidth);
    const int words = (n + 63) / 64;
    const int lookaheadK = std::min(n, 25);

    BoundPrecomp bp(problem, n <= 200);

    // Precompute deterministic Zobrist hashes per customer for O(1) visited-set deduplication
    std::vector<uint64_t> nodeHash(n + 1, 0);
    {
        uint64_t x = 0x9e3779b97f4a7c15ULL ^ static_cast<uint64_t>(cfg.seed);
        for (int v = 1; v <= n; ++v) {
            x += 0x9e3779b97f4a7c15ULL;
            uint64_t z = x;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            nodeHash[v] = z ^ (z >> 31);
        }
    }

    auto isBitSet = [](const std::vector<uint64_t> &bits, int v) noexcept -> bool {
        int idx = v - 1;
        return (bits[idx >> 6] & (uint64_t{1} << (idx & 63))) != 0ULL;
    };
    auto setBit = [](std::vector<uint64_t> &bits, int v) noexcept {
        int idx = v - 1;
        bits[idx >> 6] |= (uint64_t{1} << (idx & 63));
    };

    struct ParentRef {
        int32_t parentIdx;
        int32_t node;
    };

    struct BeamState {
        std::vector<uint64_t> visited;
        uint64_t maskHash = 0;
        int node = 0;
        int64_t time = 0;
        int64_t cost = 0;
        int64_t remMinIn = 0;
        int64_t score = 0;
        int32_t histIdx = -1;
    };

    int64_t totalMinIn = 0;
    for (int v = 1; v <= n; ++v) totalMinIn += bp.minIn[v];

    std::vector<std::vector<ParentRef>> history(n + 1);
    std::vector<BeamState> beam;
    beam.reserve(W);

    // Initialize beam at layer 0 (depot 0)
    BeamState root;
    root.visited.assign(words, 0ULL);
    root.maskHash = 0;
    root.node = 0;
    root.time = 0;
    root.cost = 0;
    root.remMinIn = totalMinIn;
    root.score = totalMinIn;
    root.histIdx = -1;
    beam.push_back(std::move(root));

    bool timedOut = false;

    for (int layer = 1; layer <= n && !beam.empty(); ++layer) {
        if (timer.isTimeUp(cfg.timeLimitSec)) {
            timedOut = true;
            break;
        }

        struct CandExp {
            int parentBeamIdx;
            int nextNode;
            int64_t newTime;
            int64_t newCost;
            int64_t newRemMinIn;
            int64_t score;
            uint64_t nextHash;
        };

        std::vector<CandExp> candidates;
        candidates.reserve(beam.size() * static_cast<size_t>(std::min(n - layer + 1, cfg.beamBranchLimit)));

        const int branchCap = (n > 80) ? cfg.beamBranchLimit : n;

        for (int bIdx = 0; bIdx < static_cast<int>(beam.size()); ++bIdx) {
            const auto &st = beam[bIdx];
            ++stats.nodesVisited;

            // Collect urgent unvisited customers for fast lookahead feasibility check
            int urgentBuf[25];
            int urgentCnt = 0;
            for (int v : bp.deadlineOrder) {
                if (!isBitSet(st.visited, v)) {
                    urgentBuf[urgentCnt++] = v;
                    if (urgentCnt == lookaheadK) break;
                }
            }

            // Rank candidate next nodes from st.node if n is large
            struct LocalNext {
                int v;
                int64_t fin;
                int64_t stepCost;
                int64_t key;
            };
            std::vector<LocalNext> localCands;
            localCands.reserve(n - layer + 1);

            for (int v : bp.deadlineOrder) {
                if (isBitSet(st.visited, v)) continue;
                int64_t fin = 0;
                if (!stepFeasible(problem, st.node, st.time, v, fin)) {
                    ++stats.nodesPruned;
                    continue;
                }
                // Lookahead feasibility check against top urgent unvisited customers
                bool safe = true;
                for (int ui = 0; ui < urgentCnt; ++ui) {
                    int u = urgentBuf[ui];
                    if (u == v) continue;
                    const auto &cu = problem.customers[u];
                    int64_t arrU = bp.hasSP ? (fin + bp.minTimeTo(v, u, problem)) : fin;
                    int64_t startU = (arrU > cu.e) ? arrU : static_cast<int64_t>(cu.e);
                    if (startU + cu.s > cu.l) {
                        safe = false;
                        break;
                    }
                }
                if (!safe) {
                    ++stats.nodesPruned;
                    continue;
                }

                int64_t stepCost = problem.getTravel(st.node, v);
                int64_t waitTime = std::max<int64_t>(0, static_cast<int64_t>(problem.customers[v].e) - (st.time + stepCost));
                int64_t slack = static_cast<int64_t>(problem.customers[v].l) - fin;
                int64_t localKey = stepCost * 4 + waitTime + slack / 8;
                localCands.push_back({v, fin, stepCost, localKey});
            }

            if (static_cast<int>(localCands.size()) > branchCap) {
                std::nth_element(localCands.begin(),
                                 localCands.begin() + branchCap,
                                 localCands.end(),
                                 [](const LocalNext &a, const LocalNext &b) {
                                     return a.key < b.key;
                                 });
                localCands.resize(branchCap);
            }

            for (const auto &lc : localCands) {
                int64_t newCost = st.cost + lc.stepCost;
                int64_t newRemMinIn = st.remMinIn - bp.minIn[lc.v];
                // Global beam ranking score: cost + admissible lower bound + mild finish-time tie-break
                int64_t score = (newCost + newRemMinIn) * 8 + lc.fin / 16;
                uint64_t nh = st.maskHash ^ nodeHash[lc.v];
                candidates.push_back({bIdx, lc.v, lc.fin, newCost, newRemMinIn, score, nh});
            }
        }

        if (candidates.empty()) {
            beam.clear();
            break;
        }

        // Deduplicate states with identical (visitedHash, nextNode), keeping best score
        std::unordered_map<uint64_t, size_t> dedup;
        dedup.reserve(candidates.size() * 2 + 16);
        std::vector<CandExp> uniqueCands;
        uniqueCands.reserve(candidates.size());

        for (const auto &c : candidates) {
            uint64_t key = c.nextHash ^ (static_cast<uint64_t>(c.nextNode) * 0x9e3779b97f4a7c15ULL);
            auto it = dedup.find(key);
            if (it == dedup.end()) {
                dedup.emplace(key, uniqueCands.size());
                uniqueCands.push_back(c);
            } else {
                auto &prev = uniqueCands[it->second];
                if (c.score < prev.score || (c.score == prev.score && c.newTime < prev.newTime)) {
                    prev = c;
                }
                ++stats.nodesPruned;
            }
        }

        if (static_cast<int>(uniqueCands.size()) > W) {
            std::nth_element(uniqueCands.begin(),
                             uniqueCands.begin() + W,
                             uniqueCands.end(),
                             [](const CandExp &a, const CandExp &b) {
                                 if (a.score != b.score) return a.score < b.score;
                                 return a.newTime < b.newTime;
                             });
            uniqueCands.resize(W);
        }

        std::vector<BeamState> nextBeam;
        nextBeam.reserve(uniqueCands.size());
        auto &layerHist = history[layer];
        layerHist.reserve(uniqueCands.size());

        for (const auto &c : uniqueCands) {
            const auto &parent = beam[c.parentBeamIdx];
            int32_t hIdx = static_cast<int32_t>(layerHist.size());
            layerHist.push_back({parent.histIdx, c.nextNode});

            BeamState ns;
            ns.visited = parent.visited;
            setBit(ns.visited, c.nextNode);
            ns.maskHash = c.nextHash;
            ns.node = c.nextNode;
            ns.time = c.newTime;
            ns.cost = c.newCost;
            ns.remMinIn = c.newRemMinIn;
            ns.score = c.score;
            ns.histIdx = hIdx;
            nextBeam.push_back(std::move(ns));
        }

        beam = std::move(nextBeam);
    }

    if (!timedOut && !beam.empty()) {
        int bestIdx = 0;
        for (int i = 1; i < static_cast<int>(beam.size()); ++i) {
            if (beam[i].cost < beam[bestIdx].cost ||
                (beam[i].cost == beam[bestIdx].cost && beam[i].time < beam[bestIdx].time)) {
                bestIdx = i;
            }
        }
        std::vector<int> route(n);
        int32_t hIdx = beam[bestIdx].histIdx;
        for (int layer = n; layer >= 1; --layer) {
            route[layer - 1] = history[layer][hIdx].node;
            hIdx = history[layer][hIdx].parentIdx;
        }
        bestSol.route = std::move(route);
        evaluateSolution(problem, bestSol, true);
    }

    stats.timedOut = timedOut;
    stats.optimal = false; // Beam search is a bounded-width heuristic in general
    stats.elapsedSec = timer.elapsedSeconds();
    if (outStats) *outStats = stats;
    return bestSol;
}
