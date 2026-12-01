#ifndef BASELINE_GVNS_MODEL_HPP
#define BASELINE_GVNS_MODEL_HPP

#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace baseline {

/**
 * Monotonic wall-clock timer backed by `std::chrono::steady_clock`.
 */
class WallTimer {
public:
    WallTimer() : start_(std::chrono::steady_clock::now()) {}

    void reset() noexcept {
        start_ = std::chrono::steady_clock::now();
    }

    double elapsedSeconds() const noexcept {
        auto now = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(now - start_).count();
    }

private:
    std::chrono::steady_clock::time_point start_;
};

/**
 * Standardized Open-TSPTW instance model (`open_travel_v2`) for the GVNS baseline:
 * - Vertices `V = {0, 1, ..., n}` with depot `0` (`F_0 = 0`) and customers `1..n`.
 * - Each customer `u` has `earliest[u]` (`e_u`), `latest[u]` (`l_u`), `service[u]` (`s_u`),
 *   and `latestStart[u] = l_u - s_u` (matching `duedate` in da Silva & Urrutia, 2010).
 * - Precomputes `compatible(u, v)` indicating whether `u` can precede `v` in a feasible tour.
 */
struct Instance {
    int n = 0;
    std::vector<int> earliest;
    std::vector<int> latest;
    std::vector<int> service;
    std::vector<int> latestStart;
    std::vector<int> travelMatrix;
    std::vector<uint8_t> compatible;

    Instance() = default;
    explicit Instance(int numCustomers);

    int travel(int u, int v) const noexcept {
        return travelMatrix[static_cast<size_t>(u) * (n + 1) + v];
    }

    bool isCompatible(int u, int v) const noexcept {
        return compatible[static_cast<size_t>(u) * (n + 1) + v] != 0;
    }

    bool loadFromStream(std::istream &in);
    bool loadFromFile(const std::string &filename);
    void buildCompatibilityMatrix() noexcept;
};

/**
 * Tour representation for the two-phase GVNS baseline:
 * - `tour`           : Size `n + 1` with `tour[0] = 0` fixed and `tour[1..n]` a permutation of `1..n`.
 * - `finishTime`     : Service completion time `F_k` at each tour position `k = 0..n`.
 * - `travelCost`     : Open-route objective `sum_{k=1..n} t_{tour[k-1], tour[k]}`.
 * - `penalty`        : Total time-window tardiness `sum_{k=1..n} max(0, F_k - l_{tour[k]})`.
 */
struct RouteSolution {
    std::vector<int> tour;
    std::vector<int64_t> finishTime;
    int64_t travelCost = 0;
    int64_t completionTime = 0;
    int64_t penalty = 0;
    bool feasible = false;

    RouteSolution() = default;
    explicit RouteSolution(int n);

    void printOpenRoute(std::ostream &out = std::cout) const;
};

bool evaluateFullRoute(const Instance &inst, RouteSolution &sol, bool checkPermutation = true);
void apply1ShiftMove(std::vector<int> &tour, int fromPos, int toPos) noexcept;

}

#endif
