#ifndef SOLUTION_HPP
#define SOLUTION_HPP

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

/**
 * Candidate or final route representation for the Open-TSPTW:
 * - `route`          : Permutation of customer IDs `1..n` (excluding depot `0`).
 * - `finishTime`     : Cumulative service completion time at each route position.
 * - `travelCost`     : Total travel cost along the open route (primary objective).
 * - `completionTime` : Service completion time at the final visited customer.
 * - `feasible`       : True iff `route` is a valid permutation satisfying all time windows.
 */
struct Solution {
    std::vector<int> route;
    std::vector<int64_t> finishTime;
    int64_t travelCost = 0, completionTime = 0;
    bool feasible = false;

    Solution() = default;
    Solution(int n) : route(n), finishTime(n), travelCost(0), completionTime(0), feasible(false) {}

    void print(std::ostream &out = std::cout) const {
        out << route.size() << "\n";
        for (size_t i = 0; i < route.size(); i++) {
            out << route[i] << (i + 1 < route.size() ? " " : "");
        }
        out << "\n";
    }

    void debug() {
        std::cerr << "-----\ntravelCost - completionTime - feasible\n";
        std::cerr << travelCost << " " << completionTime << " " << feasible << "\n";
        std::cerr << route.size() << "\n";
        for (int i = 0; i < static_cast<int>(route.size()); i++) {
            int64_t ft = (i < static_cast<int>(finishTime.size())) ? finishTime[i] : -1;
            std::cerr << route[i] << " " << ft << "\n";
        }
    }
};

#endif
