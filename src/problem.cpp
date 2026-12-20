#include "problem.hpp"
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>

bool Problem::loadFromFile(const std::string &filename) {
    std::ifstream file(filename);
    if (!file.is_open()) return false;
    return loadFromStream(file);
}

bool Problem::loadFromStream(std::istream &in) {
    int64_t tn64 = 0;
    if (!(in >> tn64) || tn64 < 0 || tn64 > std::numeric_limits<int>::max()) return false;
    const int tn = static_cast<int>(tn64);

    std::vector<Customer> tc(static_cast<size_t>(tn + 1));
    std::vector<int> tt(static_cast<size_t>(tn + 1) * (tn + 1));

    const int64_t minInt = std::numeric_limits<int>::min();
    const int64_t maxInt = std::numeric_limits<int>::max();

    for (int i = 1; i <= tn; i++) {
        int64_t ei = 0;
        int64_t li = 0;
        int64_t si = 0;
        if (!(in >> ei >> li >> si)) return false;
        if (ei < minInt || ei > maxInt || li < minInt || li > maxInt || si < minInt || si > maxInt) {
            return false;
        }
        tc[i].e = static_cast<int>(ei);
        tc[i].l = static_cast<int>(li);
        tc[i].s = static_cast<int>(si);
    }
    for (int i = 0; i <= tn; i++) {
        for (int j = 0; j <= tn; j++) {
            int64_t d = 0;
            if (!(in >> d)) return false;
            if (d < minInt || d > maxInt) return false;
            tt[static_cast<size_t>(i) * (tn + 1) + j] = static_cast<int>(d);
        }
    }

    n = tn;
    customers = std::move(tc);
    travel = std::move(tt);
    return true;
}
