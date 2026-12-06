#include "model.hpp"
#include <algorithm>
#include <fstream>
#include <limits>
#include <numeric>

namespace metaheuristics {

Instance::Instance(int numCustomers)
    : n(numCustomers),
      earliest(numCustomers + 1, 0),
      latest(numCustomers + 1, 0),
      service(numCustomers + 1, 0),
      latestStart(numCustomers + 1, 0),
      tightE(numCustomers + 1, 0),
      tightL(numCustomers + 1, 0),
      travelMatrix(static_cast<size_t>(numCustomers + 1) * (numCustomers + 1), 0),
      compatible(static_cast<size_t>(numCustomers + 1) * (numCustomers + 1), 1),
      candidates(numCustomers + 1) {}

bool Instance::loadFromFile(const std::string &filename) {
    std::ifstream in(filename);
    if (!in.is_open()) return false;
    return loadFromStream(in);
}

bool Instance::loadFromStream(std::istream &in) {
    int numCustomers = 0;
    if (!(in >> numCustomers) || numCustomers < 0) return false;

    Instance tmp(numCustomers);
    for (int u = 1; u <= numCustomers; u++) {
        if (!(in >> tmp.earliest[u] >> tmp.latest[u] >> tmp.service[u])) {
            return false;
        }
        tmp.latestStart[u] = tmp.latest[u] - tmp.service[u];
    }

    for (int u = 0; u <= numCustomers; u++) {
        for (int v = 0; v <= numCustomers; v++) {
            if (!(in >> tmp.travelMatrix[static_cast<size_t>(u) * (numCustomers + 1) + v])) {
                return false;
            }
        }
    }

    tmp.preprocess(40);
    *this = std::move(tmp);
    return true;
}

void Instance::preprocess(int candidateK) {
    const int total = n + 1;
    tightE.assign(total, 0);
    tightL.assign(total, 0);
    for (int u = 1; u <= n; u++) {
        tightE[u] = earliest[u];
        tightL[u] = latest[u];
    }

    // 1. Average edge travel cost (for temperature & penalty scaling).
    int64_t sumEdge = 0;
    int64_t cntEdge = 0;
    for (int u = 0; u <= n; u++) {
        for (int v = 1; v <= n; v++) {
            if (u == v) continue;
            sumEdge += travel(u, v);
            cntEdge++;
        }
    }
    avgTravelCost = (cntEdge > 0 && sumEdge > 0)
        ? (static_cast<double>(sumEdge) / static_cast<double>(cntEdge))
        : 1.0;

    // 2. Exact Open-TSPTW earliest arrival tightening from depot and pairwise compatibility.
    for (int u = 1; u <= n; u++) {
        int64_t fromDepot = static_cast<int64_t>(travel(0, u));
        if (fromDepot > tightE[u]) {
            tightE[u] = fromDepot;
        }
    }

    std::fill(compatible.begin(), compatible.end(), static_cast<uint8_t>(1));
    for (int u = 0; u <= n; u++) {
        compatible[static_cast<size_t>(u) * total + u] = 0;
        const int64_t earliestLeaveU = tightE[u] + service[u];
        for (int v = 1; v <= n; v++) {
            if (u == v) continue;
            const int64_t arrivalV = earliestLeaveU + travel(u, v);
            const int64_t finishV = std::max<int64_t>(arrivalV, tightE[v]) + service[v];
            if (finishV > tightL[v]) {
                compatible[static_cast<size_t>(u) * total + v] = 0;
            }
        }
    }

    // Iterative bound tightening (Dumas et al., 1995 adapted for Open-TSPTW).
    constexpr int64_t INF = std::numeric_limits<int64_t>::max() / 4;
    for (int pass = 0; pass < 4; pass++) {
        bool changed = false;
        for (int v = 1; v <= n; v++) {
            int64_t minPredArr = INF;
            for (int u = 0; u <= n; u++) {
                if (!isCompatible(u, v)) continue;
                int64_t arr = tightE[u] + service[u] + travel(u, v);
                if (arr < minPredArr) minPredArr = arr;
            }
            if (minPredArr < INF && minPredArr > tightE[v]) {
                tightE[v] = minPredArr;
                changed = true;
            }
        }
        if (changed) {
            for (int u = 0; u <= n; u++) {
                const int64_t earliestLeaveU = tightE[u] + service[u];
                for (int v = 1; v <= n; v++) {
                    if (!isCompatible(u, v)) continue;
                    const int64_t arrivalV = earliestLeaveU + travel(u, v);
                    const int64_t finishV = std::max<int64_t>(arrivalV, tightE[v]) + service[v];
                    if (finishV > tightL[v]) {
                        compatible[static_cast<size_t>(u) * total + v] = 0;
                    }
                }
            }
        } else {
            break;
        }
    }

    // 3. Build K-nearest candidate lists combining travel cost and temporal proximity.
    candidates.assign(total, {});
    const int kLimit = std::min(std::max(1, candidateK), std::max(0, n - 1));
    std::vector<std::pair<int64_t, int>> scored;
    scored.reserve(n);

    for (int u = 0; u <= n; u++) {
        scored.clear();
        for (int v = 1; v <= n; v++) {
            if (u == v) continue;
            int64_t distScore = static_cast<int64_t>(travel(u, v)) * 10;
            if (!isCompatible(u, v) && !isCompatible(v, u)) {
                distScore += 100000000LL;
            }
            int64_t timeDiff = std::abs((tightE[u] + tightL[u]) - (tightE[v] + tightL[v])) / 4;
            scored.emplace_back(distScore + timeDiff, v);
        }
        if (static_cast<int>(scored.size()) > kLimit) {
            std::nth_element(scored.begin(), scored.begin() + kLimit, scored.end());
            scored.resize(kLimit);
        }
        std::sort(scored.begin(), scored.end());
        candidates[u].reserve(scored.size());
        for (const auto &p : scored) {
            candidates[u].push_back(p.second);
        }
    }
}

RouteSolution::RouteSolution(int n)
    : tour(n + 1, 0),
      finishTime(n + 1, 0),
      travelCost(0),
      completionTime(0),
      penalty(0),
      feasible(false) {
    for (int k = 0; k <= n; k++) {
        tour[k] = k;
    }
}

void RouteSolution::printOpenRoute(std::ostream &out) const {
    const int n = (tour.empty()) ? 0 : static_cast<int>(tour.size()) - 1;
    out << n << "\n";
    for (int k = 1; k <= n; k++) {
        out << tour[k] << (k < n ? " " : "");
    }
    out << "\n";
}

void RouteSolution::debug(std::ostream &out) const {
    out << "-----\ntravelCost - completionTime - penalty - feasible\n";
    out << travelCost << " " << completionTime << " " << penalty << " " << feasible << "\n";
}

bool evaluateFullRoute(const Instance &inst, RouteSolution &sol, bool checkPermutation) {
    const int n = inst.n;
    if (static_cast<int>(sol.tour.size()) != n + 1 || sol.tour[0] != 0) {
        sol.feasible = false;
        sol.penalty = std::numeric_limits<int64_t>::max() / 4;
        return false;
    }

    if (checkPermutation) {
        std::vector<uint8_t> seen(n + 1, 0);
        for (int k = 1; k <= n; k++) {
            int u = sol.tour[k];
            if (u < 1 || u > n || seen[u]) {
                sol.feasible = false;
                sol.penalty = std::numeric_limits<int64_t>::max() / 4;
                return false;
            }
            seen[u] = 1;
        }
    }

    sol.finishTime.resize(n + 1);
    sol.finishTime[0] = 0;

    int64_t currFinish = 0;
    int64_t totalCost = 0;
    int64_t totalPenalty = 0;

    for (int k = 1; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        const int edgeCost = inst.travel(u, v);

        totalCost += edgeCost;
        const int64_t arrivalV = currFinish + edgeCost;
        const int64_t startV = std::max<int64_t>(arrivalV, static_cast<int64_t>(inst.earliest[v]));
        currFinish = startV + inst.service[v];
        sol.finishTime[k] = currFinish;

        if (currFinish > inst.latest[v]) {
            totalPenalty += (currFinish - inst.latest[v]);
        }
    }

    sol.travelCost = totalCost;
    sol.completionTime = currFinish;
    sol.penalty = totalPenalty;
    sol.feasible = (totalPenalty == 0);
    return sol.feasible;
}

bool evaluateSuffix(const Instance &inst, RouteSolution &sol, int startPos) {
    const int n = inst.n;
    if (startPos <= 1 || static_cast<int>(sol.finishTime.size()) != n + 1) {
        return evaluateFullRoute(inst, sol, false);
    }

    int64_t currFinish = sol.finishTime[startPos - 1];
    for (int k = startPos; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        const int64_t arrivalV = currFinish + inst.travel(u, v);
        const int64_t startV = std::max<int64_t>(arrivalV, static_cast<int64_t>(inst.earliest[v]));
        currFinish = startV + inst.service[v];
        sol.finishTime[k] = currFinish;
    }

    int64_t totalCost = 0;
    int64_t totalPenalty = 0;
    for (int k = 1; k <= n; k++) {
        const int u = sol.tour[k - 1];
        const int v = sol.tour[k];
        totalCost += inst.travel(u, v);
        if (sol.finishTime[k] > inst.latest[v]) {
            totalPenalty += (sol.finishTime[k] - inst.latest[v]);
        }
    }

    sol.travelCost = totalCost;
    sol.completionTime = currFinish;
    sol.penalty = totalPenalty;
    sol.feasible = (totalPenalty == 0);
    return sol.feasible;
}

} // namespace metaheuristics
