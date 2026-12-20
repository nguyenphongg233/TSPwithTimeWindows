#ifndef TIME_WARP_MONOID_HPP
#define TIME_WARP_MONOID_HPP

#include "problem.hpp"
#include <algorithm>
#include <cstdint>

/**
 * Exact O(1) directional schedule summary under Vidal's Time-Warp relaxation:
 * - For any arrival time `t` at the first customer of the represented segment:
 *     1. `totalTimeWarp(t) = tw + max(0, t - lat)`
 *     2. `finishTime(t)    = clamp(t, finA, finB) + finAdd`  (with `finA <= finB`)
 * - When `finA == finB == 0`, the exit completion time is constant (`finAdd`)
 *   regardless of arrival time `t` due to downstream waiting or time-warp clamping.
 * - Whenever `totalTimeWarp(t) == 0`, the segment schedule is strictly feasible
 *   and `finishTime(t)` equals the exact Open-TSPTW completion time.
 */
struct DirMonoid {
    int64_t cost   = 0;
    int64_t tw     = 0;
    int64_t lat    = 0;
    int64_t finA   = 0;
    int64_t finB   = 0;
    int64_t finAdd = 0;

    static DirMonoid fromCustomer(const Customer &c) noexcept {
        DirMonoid m;
        const int64_t a = c.e;
        const int64_t b = static_cast<int64_t>(c.l) - c.s;
        m.cost = 0;
        if (a <= b) {
            m.tw = 0;
            m.lat = b;
            m.finA = a;
            m.finB = b;
            m.finAdd = c.s;
        } else {
            m.tw = a - b;
            m.lat = a;
            m.finA = 0;
            m.finB = 0;
            m.finAdd = c.l;
        }
        return m;
    }

    int64_t evalTimeWarp(int64_t arrivalAtFirst) const noexcept {
        return tw + std::max<int64_t>(0, arrivalAtFirst - lat);
    }

    int64_t evalFinishTime(int64_t arrivalAtFirst) const noexcept {
        if (finA == finB) {
            return finA + finAdd;
        }
        return std::clamp(arrivalAtFirst, finA, finB) + finAdd;
    }
};

/**
 * Concatenates two directional monoid summaries `a` followed by `b` across
 * a directed arc with travel time/cost `distAB` in exact `O(1)` time.
 */
inline DirMonoid mergeDirMonoid(const DirMonoid &a, const DirMonoid &b, int64_t distAB) noexcept {
    DirMonoid c;
    c.cost = a.cost + distAB + b.cost;

    if (a.finA == a.finB) {
        const int64_t constFinA = a.finA + a.finAdd;
        const int64_t arrB = constFinA + distAB;
        c.tw = a.tw + b.tw + std::max<int64_t>(0, arrB - b.lat);
        c.lat = a.lat;
        c.finA = 0;
        c.finB = 0;
        c.finAdd = b.evalFinishTime(arrB);
        return c;
    }

    const int64_t k = b.lat - a.finAdd - distAB;
    if (k >= a.finB) {
        c.tw = a.tw + b.tw;
        c.lat = a.lat;
    } else if (k >= a.finA) {
        c.tw = a.tw + b.tw;
        c.lat = k;
    } else {
        c.tw = a.tw + b.tw + (a.finA - k);
        c.lat = a.finA;
    }

    if (b.finA == b.finB) {
        c.finA = 0;
        c.finB = 0;
        c.finAdd = b.finA + b.finAdd;
        return c;
    }

    const int64_t lowB = b.finA - a.finAdd - distAB;
    const int64_t highB = b.finB - a.finAdd - distAB;
    if (a.finB <= lowB) {
        c.finA = 0;
        c.finB = 0;
        c.finAdd = b.finA + b.finAdd;
    } else if (a.finA >= highB) {
        c.finA = 0;
        c.finB = 0;
        c.finAdd = b.finB + b.finAdd;
    } else {
        c.finA = std::max(a.finA, lowB);
        c.finB = std::min(a.finB, highB);
        c.finAdd = a.finAdd + distAB + b.finAdd;
    }
    return c;
}

/**
 * Bidirectional route-segment summary supporting `O(1)` concatenation and `O(1)`
 * orientation reversal on both symmetric and asymmetric instances:
 * - `first`, `last` : First and last customer IDs of the forward segment.
 * - `fwd`           : Forward directional monoid (`first -> ... -> last`).
 * - `rev`           : Reversed directional monoid (`last -> ... -> first`).
 */
struct BiSegment {
    int first = 0;
    int last  = 0;
    int len   = 0;
    DirMonoid fwd;
    DirMonoid rev;

    static BiSegment empty() noexcept {
        return BiSegment{};
    }

    static BiSegment fromCustomer(int u, const Customer &c) noexcept {
        BiSegment s;
        s.first = u;
        s.last = u;
        s.len = 1;
        s.fwd = DirMonoid::fromCustomer(c);
        s.rev = s.fwd;
        return s;
    }

    BiSegment reversed() const noexcept {
        BiSegment r = *this;
        std::swap(r.first, r.last);
        std::swap(r.fwd, r.rev);
        return r;
    }
};

/**
 * Concatenates two non-empty or empty bidirectional segments `a` and `b` using
 * `Problem::getTravel` for both forward `(a.last, b.first)` and reverse `(b.first, a.last)`.
 */
inline BiSegment mergeBiSegment(const Problem &prob, const BiSegment &a, const BiSegment &b) noexcept {
    if (a.len == 0) return b;
    if (b.len == 0) return a;

    BiSegment c;
    c.first = a.first;
    c.last = b.last;
    c.len = a.len + b.len;
    c.fwd = mergeDirMonoid(a.fwd, b.fwd, prob.getTravel(a.last, b.first));
    c.rev = mergeDirMonoid(b.rev, a.rev, prob.getTravel(b.first, a.last));
    return c;
}

/**
 * Full-tour evaluation metrics obtained by attaching depot `0` at time `0`
 * to the front of a `BiSegment`.
 */
struct TourMetrics {
    int64_t travelCost     = 0;
    int64_t timeWarp       = 0;
    int64_t completionTime = 0;
    bool feasible          = true;

    int64_t penalizedCost(double lambdaTW) const noexcept {
        if (timeWarp == 0) return travelCost;
        const double pen = static_cast<double>(timeWarp) * lambdaTW;
        if (pen >= 4.0e17) return 400000000000000000LL;
        return travelCost + static_cast<int64_t>(pen + 0.5);
    }
};

/**
 * Evaluates a `BiSegment` as an Open-TSPTW route departing from depot `0` at time `0` in `O(1)`.
 */
inline TourMetrics evalTourSegment(const Problem &prob, const BiSegment &seg) noexcept {
    TourMetrics m;
    if (seg.len <= 0) {
        m.travelCost = 0;
        m.timeWarp = 0;
        m.completionTime = 0;
        m.feasible = true;
        return m;
    }
    const int64_t d0 = prob.getTravel(0, seg.first);
    m.travelCost = d0 + seg.fwd.cost;
    m.timeWarp = seg.fwd.evalTimeWarp(d0);
    m.completionTime = seg.fwd.evalFinishTime(d0);
    m.feasible = (m.timeWarp == 0);
    return m;
}

#endif
