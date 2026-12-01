#include "gvns_model.hpp"
#include <algorithm>
#include <fstream>

namespace baseline {

Instance::Instance(int numCustomers)
    : n(numCustomers),
      earliest(numCustomers + 1, 0),
      latest(numCustomers + 1, 0),
      service(numCustomers + 1, 0),
      latestStart(numCustomers + 1, 0),
      travelMatrix(static_cast<size_t>(numCustomers + 1) * (numCustomers + 1), 0),
      compatible(static_cast<size_t>(numCustomers + 1) * (numCustomers + 1), 1) {}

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

    tmp.buildCompatibilityMatrix();
    *this = std::move(tmp);
    return true;
}

void Instance::buildCompatibilityMatrix() noexcept {
    const int total = n + 1;
    std::fill(compatible.begin(), compatible.end(), static_cast<uint8_t>(1));

    for (int u = 0; u <= n; u++) {
        compatible[static_cast<size_t>(u) * total + u] = 0;
        const int64_t earliestLeaveU = static_cast<int64_t>(earliest[u]) + service[u];
        for (int v = 1; v <= n; v++) {
            if (u == v) continue;
            const int64_t arrivalV = earliestLeaveU + travel(u, v);
            const int64_t finishV = std::max<int64_t>(arrivalV, earliest[v]) + service[v];
            if (finishV > latest[v]) {
                compatible[static_cast<size_t>(u) * total + v] = 0;
            }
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

bool evaluateFullRoute(const Instance &inst, RouteSolution &sol, bool checkPermutation) {
    const int n = inst.n;
    if (static_cast<int>(sol.tour.size()) != n + 1 || sol.tour[0] != 0) {
        sol.feasible = false;
        return false;
    }

    if (checkPermutation) {
        std::vector<uint8_t> seen(n + 1, 0);
        for (int k = 1; k <= n; k++) {
            int u = sol.tour[k];
            if (u < 1 || u > n || seen[u]) {
                sol.feasible = false;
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
        const int64_t startV = std::max<int64_t>(arrivalV, inst.earliest[v]);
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

void apply1ShiftMove(std::vector<int> &tour, int fromPos, int toPos) noexcept {
    if (fromPos == toPos) return;
    const int movedNode = tour[fromPos];
    if (toPos > fromPos) {
        for (int k = fromPos; k < toPos; k++) {
            tour[k] = tour[k + 1];
        }
    } else {
        for (int k = fromPos; k > toPos; k--) {
            tour[k] = tour[k - 1];
        }
    }
    tour[toPos] = movedNode;
}

}
