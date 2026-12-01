#ifndef PROBLEM_HPP
#define PROBLEM_HPP

#include <istream>
#include <string>
#include <vector>

/**
 * Time-window and service parameters for a single customer in Open-TSPTW:
 * - `e` (earliest) : Earliest allowed service start time.
 * - `l` (latest)   : Latest allowed service completion time.
 * - `s` (service)  : Service duration at this customer.
 */
struct Customer {
    int e, l, s;

    explicit Customer(int e, int l, int s) : e(e), l(l), s(s) {}
    Customer() : Customer(0, 0, 0) {}
};

/**
 * Input instance model for the Open-TSPTW (`open_travel_v2`):
 * - Node `0` represents the starting depot at time 0; nodes `1..n` are customers.
 * - The `(n + 1) x (n + 1)` travel time/cost matrix is stored as a contiguous 1D
 *   flat vector `travel` to maximize cache locality for instances up to N = 1000.
 */
struct Problem {
    int n = 0;
    std::vector<Customer> customers;
    std::vector<int> travel;

    Problem() = default;
    explicit Problem(int n) : n(n) {
        customers.resize(n + 1);
        travel.resize(static_cast<size_t>(n + 1) * (n + 1));
    }

    int getTravel(int u, int v) const noexcept {
        return travel[static_cast<size_t>(u) * (n + 1) + v];
    }

    bool loadFromStream(std::istream &in);
    bool loadFromFile(const std::string &filename);
};

#endif
